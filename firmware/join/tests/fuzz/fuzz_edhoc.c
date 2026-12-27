// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the readers of the three EDHOC messages
 * (src/edhoc/edhoc_r.c, edhoc_i.c). The first octet says where the rest
 * goes:
 *
 *   0  message_1 to a new responder (the join server's side)
 *   1  message_2 to an initiator (a node) that has sent its message_1
 *   2  the same with the rest as PLAINTEXT_2, encrypted here as a
 *      responder does it
 *   3  message_3 to a responder that has sent its message_2
 *   4  the same with the rest as PLAINTEXT_3, encrypted here with the K_3
 *      of that run
 *
 * The two sides and the run between them are made once, with fixed keys.
 * Only the true answers of that run prove a key (they are among the first
 * inputs, also with external authorization data that the MAC counts,
 * RFC 9528 3.8); 2 and 4 let any other plaintext reach the readers behind
 * the encryption.
 *
 * What must hold: a message is only taken with the credential of the one
 * side that could make its MAC; the peer's connection identifier is the
 * one in its message; an answer fits its buffer; after a refusal the
 * context holds no key.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/join/edhoc.h>

#include "edhoc/edhoc_priv.h"

#include "fuzz_common.h"
#include "world.h"

static struct world_net net;
static struct world_node node;
static struct onrp_edhoc_cfg cfg_r, cfg_i;
static struct onrp_edhoc wait_i; /* the initiator after its message_1 */
static struct onrp_edhoc_half wait_r; /* the responder after its message_2 */
static uint8_t eph_r[ONRP_JOIN_P256_LEN], m1[64], m2[ONRP_COJP_MSG_MAX], m3[ONRP_COJP_MSG_MAX];
static uint8_t pt2[PT_MAX], pt3[PT_MAX], pt2_ead[PT_MAX], pt3_ead[PT_MAX];
static size_t m1_len, m2_len, m3_len, pt2_len, pt3_len, pt2_ead_len, pt3_ead_len;

static const uint8_t C_R = 0x27;
/* An EAD field: three octets of padding (RFC 9528 3.8.1) and an item with
 * a label no side knows, not critical. */
static const uint8_t EAD[] = {0x00, 0x41, 0xe9, 0x18, 0x2a, 0x43, 0x01, 0x02, 0x03};

/* The peer's credential by value, as both sides of a join take it. */
static int by_value(void *user, const struct onrp_edhoc_peer *peer, uint8_t *cred, size_t cap,
		    size_t *cred_len)
{
	if (peer->ccs == NULL || peer->ccs_len > cap) {
		return -ENOENT;
	}
	memcpy(cred, peer->ccs, peer->ccs_len);
	*cred_len = peer->ccs_len;
	return 0;
}

static bool wiped(const struct onrp_edhoc *e)
{
	return fuzz_all_zero(e->eph_sk, sizeof(e->eph_sk)) && fuzz_all_zero(e->th, sizeof(e->th)) &&
	       fuzz_all_zero(e->prk_2e, sizeof(e->prk_2e)) &&
	       fuzz_all_zero(e->prk_3e2m, sizeof(e->prk_3e2m)) &&
	       fuzz_all_zero(e->prk_4e3m, sizeof(e->prk_4e3m)) &&
	       fuzz_all_zero(e->prk_out, sizeof(e->prk_out)) && !onrp_edhoc_done(e);
}

static void responder_new(struct onrp_edhoc *e)
{
	FUZZ_CHECK(onrp_edhoc_init(e, false, &cfg_r, &C_R, 1) == 0);
	onrp_edhoc_set_ephemeral(e, eph_r);
}

/* PLAINTEXT_2 (c_r given) or PLAINTEXT_3 (c_r NULL) of cfg's side, with
 * ead at its end and in its MAC (RFC 9528 5.3.2, 5.4.2). Its length. */
static size_t plaintext(uint8_t pt[PT_MAX], const struct onrp_edhoc_cfg *cfg, const uint8_t *c_r,
			const uint8_t *prk, const uint8_t *th, const uint8_t *ead, size_t ead_len)
{
	uint8_t mac[MAC_LEN], idmap[IDMAP_MAX];
	struct onrp_cbor_w w;
	int n = edhoc_own_idmap(cfg, idmap, sizeof(idmap));

	FUZZ_CHECK(n > 0 && edhoc_mac(prk, c_r != NULL ? 2 : 6, c_r, 1, idmap, (size_t)n, th,
				      cfg->cred, cfg->cred_len, ead, ead_len, mac) == 0);
	onrp_cbor_w_init(&w, pt, PT_MAX);
	if (c_r != NULL) {
		edhoc_cid_write(&w, c_r, 1);
	}
	edhoc_own_id_plain(&w, cfg);
	onrp_cbor_bstr(&w, mac, sizeof(mac));
	onrp_cbor_raw(&w, ead, ead_len);
	FUZZ_CHECK(onrp_cbor_w_done(&w) > 0);
	return (size_t)onrp_cbor_w_done(&w);
}

/* The fixed run: message_1, message_2 and message_3 of the two sides. */
static void setup(void)
{
	static const uint8_t c_i = 0x05, bstr32[2] = {0x58, 0x20};
	struct onrp_edhoc r, i;
	uint8_t eph_i[ONRP_JOIN_P256_LEN], x[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN];
	uint8_t th2[ONRP_JOIN_HASH_LEN];

	fuzz_random_seed(1);
	world_net_make(&net, 0x4A);
	world_node_make(&node, 0xb2);
	cfg_r = (struct onrp_edhoc_cfg){.sk = net.sk, .cred = net.cred, .cred_len = net.cred_len,
					.kid = &net.kid, .kid_len = 1, .by_value = true,
					.peer_cred = by_value};
	cfg_i = (struct onrp_edhoc_cfg){.sk = node.sk, .cred = node.cred,
					.cred_len = node.cred_len, .kid = node.eui64, .kid_len = 8,
					.by_value = true, .peer_cred = by_value};
	FUZZ_CHECK(onrp_join_p256_keygen(eph_i, x, y) == 0);
	FUZZ_CHECK(onrp_join_p256_keygen(eph_r, x, y) == 0);

	FUZZ_CHECK(onrp_edhoc_init(&i, true, &cfg_i, &c_i, 1) == 0);
	onrp_edhoc_set_ephemeral(&i, eph_i);
	FUZZ_CHECK(onrp_edhoc_msg1(&i, m1, sizeof(m1), &m1_len) == 0);
	wait_i = i;
	responder_new(&r);
	FUZZ_CHECK(onrp_edhoc_msg2(&r, m1, m1_len, m2, sizeof(m2), &m2_len) == 0);
	FUZZ_CHECK(onrp_edhoc_save(&r, &wait_r) == 0);
	FUZZ_CHECK(onrp_edhoc_msg3(&i, m2, m2_len, m3, sizeof(m3), &m3_len) == 0);
	FUZZ_CHECK(onrp_edhoc_finish(&r, m3, m3_len) == 0);

	/* The two plaintexts of that run: PLAINTEXT_2 = (C_R, ID_CRED_R, MAC_2)
	 * is message_2 with the key stream taken off; PLAINTEXT_3 = (ID_CRED_I,
	 * MAC_3) with the initiator's MAC made again. */
	pt2_len = m2_len - 2U - ONRP_JOIN_P256_LEN;
	FUZZ_CHECK(fuzz_seal_msg2(m1, m1_len, eph_r, &m2[2 + ONRP_JOIN_P256_LEN], pt2_len, m3,
				  sizeof(m3)) == m2_len);
	memcpy(pt2, &m3[2 + ONRP_JOIN_P256_LEN], pt2_len);
	i = wait_i;
	FUZZ_CHECK(onrp_edhoc_msg3(&i, m2, m2_len, m3, sizeof(m3), &m3_len) == 0);
	FUZZ_CHECK(onrp_edhoc_load(&r, &cfg_r, &wait_r) == 0);
	pt3_len = plaintext(pt3, &cfg_i, NULL, i.prk_4e3m, r.th, NULL, 0);

	/* Both again as a sender with EAD makes them; TH_2 = H(G_Y,
	 * H(message_1)) is in neither side's context any more. */
	const struct onrp_join_part parts[] = {{bstr32, 2}, {&m2[2], ONRP_JOIN_P256_LEN},
					       {bstr32, 2}, {wait_i.th, sizeof(wait_i.th)}};

	FUZZ_CHECK(onrp_join_sha256(parts, 4, th2) == 0);
	pt2_ead_len = plaintext(pt2_ead, &cfg_r, &C_R, wait_r.prk_3e2m, th2, EAD, sizeof(EAD));
	pt3_ead_len = plaintext(pt3_ead, &cfg_i, NULL, i.prk_4e3m, r.th, EAD, sizeof(EAD));

	/* The readers take both: a first input that is refused leads nowhere. */
	uint8_t sealed[ONRP_COJP_MSG_MAX], out[ONRP_COJP_MSG_MAX];
	size_t n = fuzz_seal_msg3(&cfg_r, &wait_r, pt3_ead, pt3_ead_len, sealed, sizeof(sealed));

	FUZZ_CHECK(onrp_edhoc_finish(&r, sealed, n) == 0);
	n = fuzz_seal_msg2(m1, m1_len, eph_r, pt2_ead, pt2_ead_len, sealed, sizeof(sealed));
	i = wait_i;
	FUZZ_CHECK(onrp_edhoc_msg3(&i, sealed, n, out, sizeof(out), &n) == 0);
}

/* C_I as a message_1 that was taken carries it: after METHOD, SUITES_I
 * and G_X, a byte string's content or the one octet of an int
 * (RFC 9528 3.3.2). */
static void c_i_of(const uint8_t *in, size_t len, const uint8_t **c, size_t *n)
{
	struct onrp_cbor_r r;
	const uint8_t *skip;
	uint64_t method;
	size_t k;

	onrp_cbor_r_init(&r, in, len);
	FUZZ_CHECK(onrp_cbor_get_uint(&r, &method) == 0 && onrp_cbor_get_item(&r, &skip, &k) == 0);
	FUZZ_CHECK(onrp_cbor_get_bstr(&r, &skip, &k) == 0);
	if (onrp_cbor_peek(&r) == ONRP_CBOR_BSTR) {
		FUZZ_CHECK(onrp_cbor_get_bstr(&r, c, n) == 0);
	} else {
		FUZZ_CHECK(onrp_cbor_get_item(&r, c, n) == 0 && *n == 1U);
	}
}

static void message_1(const uint8_t *in, size_t len)
{
	struct onrp_edhoc e;
	struct onrp_edhoc_half half;
	size_t cap = 96U + 2U * (len % 96U), n = 0; /* some too small for message_2 */
	uint8_t *out = malloc(cap);
	const uint8_t *c_i = NULL;

	responder_new(&e);
	if (onrp_edhoc_msg2(&e, in, len, out, cap, &n) == 0) {
		FUZZ_CHECK(n > 0U && n <= cap && onrp_edhoc_save(&e, &half) == 0);
		c_i_of(in, len, &c_i, &n);
		FUZZ_CHECK(half.c_peer_len == n && memcmp(half.c_peer, c_i, n) == 0);
	} else {
		FUZZ_CHECK(wiped(&e) && onrp_edhoc_save(&e, &half) != 0);
	}
	free(out);
}

static void message_2(const uint8_t *in, size_t len)
{
	struct onrp_edhoc e = wait_i;
	size_t n = 0, cred_len = 0, cap = 64U + 2U * (len % 96U);
	uint8_t *out = malloc(cap);
	uint8_t secret[16], salt[8];

	if (onrp_edhoc_msg3(&e, in, len, out, cap, &n) == 0) {
		const uint8_t *cred = onrp_edhoc_peer_cred(&e, &cred_len);

		FUZZ_CHECK(n > 0U && n <= cap && onrp_edhoc_done(&e));
		FUZZ_CHECK(cred_len == net.cred_len && memcmp(cred, net.cred, cred_len) == 0);
		FUZZ_CHECK(onrp_edhoc_oscore(&e, secret, salt) == 0);
	} else {
		FUZZ_CHECK(wiped(&e) && onrp_edhoc_peer_cred(&e, &cred_len) == NULL);
	}
	free(out);
}

static void message_3(const uint8_t *in, size_t len)
{
	struct onrp_edhoc e;
	size_t cred_len = 0;
	uint8_t secret[16], salt[8];

	FUZZ_CHECK(onrp_edhoc_load(&e, &cfg_r, &wait_r) == 0);
	if (onrp_edhoc_finish(&e, in, len) == 0) {
		const uint8_t *cred = onrp_edhoc_peer_cred(&e, &cred_len);

		FUZZ_CHECK(onrp_edhoc_done(&e));
		FUZZ_CHECK(cred_len == node.cred_len && memcmp(cred, node.cred, cred_len) == 0);
		FUZZ_CHECK(onrp_edhoc_oscore(&e, secret, salt) == 0);
	} else {
		FUZZ_CHECK(wiped(&e) && onrp_edhoc_peer_cred(&e, &cred_len) == NULL);
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	uint8_t sealed[ONRP_COJP_MSG_MAX + 64U];
	uint8_t *in;
	size_t len = size > 0U ? size - 1U : 0U;
	unsigned int to = size > 0U ? data[0] % 5U : 0U;

	if (size == 0U) {
		return 0;
	}
	if (to == 2U) {
		len = fuzz_seal_msg2(m1, m1_len, eph_r, &data[1], len, sealed, sizeof(sealed));
	} else if (to == 4U) {
		len = fuzz_seal_msg3(&cfg_r, &wait_r, &data[1], len, sealed, sizeof(sealed));
	}
	in = fuzz_block(to == 2U || to == 4U ? sealed : &data[1], len);
	if (to == 0U) {
		message_1(in, len);
	} else if (to <= 2U) {
		message_2(in, len);
	} else {
		message_3(in, len);
	}
	free(in);
	return 0;
}

static void seed(const char *name, uint8_t to, const uint8_t *p, size_t n)
{
	uint8_t buf[1 + ONRP_COJP_MSG_MAX] = {to};

	memcpy(&buf[1], p, n);
	fuzz_seed(name, buf, 1U + n);
}

static void seeds(void)
{
	uint8_t m1_ead[sizeof(m1) + sizeof(EAD)];

	memcpy(m1_ead, m1, m1_len);
	memcpy(&m1_ead[m1_len], EAD, sizeof(EAD));
	seed("message_1", 0, m1, m1_len);
	seed("message_1_ead", 0, m1_ead, m1_len + sizeof(EAD));
	seed("message_2", 1, m2, m2_len);
	seed("plaintext_2", 2, pt2, pt2_len);
	seed("plaintext_2_ead", 2, pt2_ead, pt2_ead_len);
	seed("message_3", 3, m3, m3_len);
	seed("plaintext_3", 4, pt3, pt3_len);
	seed("plaintext_3_ead", 4, pt3_ead, pt3_ead_len);
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	setup();
	fuzz_seeds(seeds);
	return 0;
}
