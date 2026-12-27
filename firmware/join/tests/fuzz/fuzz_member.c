// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for what a member and its join server read from each
 * other after the join (src/member/): the Parameter Update at the member,
 * the member's answer at the join server, and a member's join record that
 * another join server hands on. Both have the context of one join; the
 * first octet says where the rest goes (its top bit: the member refuses
 * the update):
 *
 *   0  a datagram to the member (the first inputs have a true update)
 *   1  a request encrypted here under the join server's key, the
 *      plaintext from the input
 *   2  a datagram to the join server as the answer to its true update
 *   3  an answer encrypted here under the member's key, the plaintext
 *      from the input
 *   4  a join record (onrp_member_record_import())
 *
 * What must hold: the member takes an update only from a request made
 * with the key, and then the one that was sent; its answer says to the
 * join server what the member did; what does not open changes neither
 * context; a record that is taken, written again, is the same record, and
 * a refused one leaves nothing behind.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/join/member.h>

#include "fuzz_common.h"

static const uint8_t TOKEN[2] = {0xAA, 0xBB};
static struct onrp_oscore server, member; /* the join server's and the member's context */
static struct onrp_oscore server_sent; /* the join server after its true update */
static struct onrp_oscore_bind bind0;
static struct onrp_cojp_update update0, taken;
static uint8_t req0[ONRP_COJP_MSG_MAX], resp0[64], pt_resp0[] = {ONRP_COAP_CHANGED};
static size_t req0_len, resp0_len;
static unsigned int takes;
static bool refuse;

static int take(void *ctx, const struct onrp_cojp_update *u)
{
	taken = *u;
	takes++;
	return refuse ? -EINVAL : 0;
}

static bool same_update(const struct onrp_cojp_update *a, const struct onrp_cojp_update *b)
{
	return a->has_keys == b->has_keys && a->seal == b->seal && a->key_index == b->key_index &&
	       memcmp(a->mac_integrity_key, b->mac_integrity_key, ONRP_COJP_KEY_LEN) == 0 &&
	       memcmp(a->mac_cipher_key, b->mac_cipher_key, ONRP_COJP_KEY_LEN) == 0 &&
	       a->mac_cfg_len == b->mac_cfg_len && memcmp(a->mac_cfg, b->mac_cfg, a->mac_cfg_len) == 0;
}

static void setup(void)
{
	static const uint8_t secret[16] = "a master secret", salt[8] = "a salt";
	static const uint8_t id_s[] = {0x05}, id_m[] = {0x27};
	struct onrp_cojp_update u;
	struct onrp_oscore m;

	FUZZ_CHECK(onrp_oscore_init(&server, secret, sizeof(secret), salt, sizeof(salt), id_s, 1,
				    id_m, 1) == 0);
	FUZZ_CHECK(onrp_oscore_init(&member, secret, sizeof(secret), salt, sizeof(salt), id_m, 1,
				    id_s, 1) == 0);
	update0 = (struct onrp_cojp_update){.has_keys = true, .key_index = 1, .seal = true,
					    .mac_cfg_len = 4, .mac_cfg = {0x08, 0x01, 0x10, 0x02}};
	memset(update0.mac_integrity_key, 0x33, sizeof(update0.mac_integrity_key));
	memset(update0.mac_cipher_key, 0x44, sizeof(update0.mac_cipher_key));
	fuzz_random_seed(1);
	server_sent = server;
	FUZZ_CHECK(onrp_member_update_request(&server_sent, &update0, 7, req0, sizeof(req0),
					      &req0_len, &bind0) == 0);
	m = member;
	FUZZ_CHECK(onrp_member_update_serve(&m, req0, req0_len, &u, take, NULL, resp0,
					    sizeof(resp0), &resp0_len) == 0);
}

/* The member's answer, read by the join server that sent the request. */
static void answer_says(const struct onrp_oscore_bind *bind, const uint8_t *resp, size_t len)
{
	struct onrp_oscore s = server_sent;

	FUZZ_CHECK(len > 0U);
	FUZZ_CHECK(onrp_member_update_answer(&s, bind, resp, len) == (refuse ? -EACCES : 0));
}

/* expect: the only update the member may take (NULL: none); must: it
 * takes it. Else the request's own octets decide: what is outside the
 * encryption may have changed, what is inside not. */
static void to_member(const uint8_t *in, size_t len, const struct onrp_cojp_update *expect,
		      bool must, const struct onrp_oscore_bind *bind)
{
	struct onrp_oscore m;
	struct onrp_cojp_update u;
	size_t cap = (len & 1U) != 0U ? ONRP_COJP_MSG_MAX : 12U, n = 0;
	uint8_t *out = malloc(cap);
	int err;

	memcpy(&m, &member, sizeof(m));
	takes = 0;
	memset(&u, 0, sizeof(u));
	err = onrp_member_update_serve(&m, in, len, &u, take, NULL, out, cap, &n);
	FUZZ_CHECK(takes == 1U || !must);
	if (takes == 1U) {
		FUZZ_CHECK(expect != NULL && same_update(&taken, expect));
		FUZZ_CHECK(same_update(&u, expect) && m.rx_any);
		FUZZ_CHECK(err == 0 ? n > 0U && n <= cap : err == -ENOBUFS && cap < 24U);
		if (err == 0 && must) {
			answer_says(bind, out, n);
		}
	} else {
		FUZZ_CHECK(err != 0 && takes == 0U && n == 0U);
		m.rx_any = member.rx_any; /* a request that opened is not taken twice */
		m.rx_high = member.rx_high;
		m.rx_window = member.rx_window;
		FUZZ_CHECK(memcmp(&m, &member, sizeof(m)) == 0);
	}
	free(out);
}

/* The update in a plaintext the member reads as one, else NULL. */
static const struct onrp_cojp_update *update_in(const uint8_t *pt, size_t pt_len,
						struct onrp_cojp_update *u)
{
	static const uint8_t j = 'j';
	struct onrp_coap m;
	unsigned int paths = 0;

	if (pt_len == 0U || pt[0] != ONRP_COAP_POST ||
	    onrp_coap_decode_body(&m, &pt[1], pt_len - 1U) != 0) {
		return NULL;
	}
	for (uint8_t i = 0; i < m.n_opt; i++) {
		if (m.opt[i].num == ONRP_COAP_OPT_URI_PATH) {
			paths += m.opt[i].len == 1U && m.opt[i].val[0] == j ? 1U : 2U;
		}
	}
	return paths == 1U && onrp_cojp_update_decode(m.payload, m.payload_len, u) == 0 ? u : NULL;
}

static void to_server(const uint8_t *in, size_t len, int expect)
{
	struct onrp_oscore s;
	int err;

	memcpy(&s, &server_sent, sizeof(s));
	err = onrp_member_update_answer(&s, &bind0, in, len);
	FUZZ_CHECK(err == 0 || err == -EACCES || err == -EBADMSG);
	FUZZ_CHECK(expect == 1 ? err != -EACCES : err == expect); /* 1: the true answer, or none */
	FUZZ_CHECK(memcmp(&s, &server_sent, sizeof(s)) == 0);
}

static void record(const uint8_t *in, size_t len)
{
	uint8_t out[ONRP_MEMBER_RECORD_MAX], again[ONRP_MEMBER_RECORD_MAX];
	struct onrp_oscore o, o2;
	struct onrp_member_state st, st2;

	if (onrp_member_record_import(in, len, &o, &st) != 0) {
		FUZZ_CHECK(fuzz_all_zero(&o, sizeof(o)) && fuzz_all_zero(&st, sizeof(st)));
		return;
	}
	FUZZ_CHECK(len == ONRP_MEMBER_RECORD_LEN);
	FUZZ_CHECK(o.sender_id_len <= ONRP_OSCORE_ID_MAX && o.recipient_id_len <= ONRP_OSCORE_ID_MAX);
	FUZZ_CHECK(onrp_member_record_export(&o, &st, out, sizeof(out)) == (int)len);
	FUZZ_CHECK(onrp_member_record_import(out, len, &o2, &st2) == 0);
	FUZZ_CHECK(onrp_member_record_export(&o2, &st2, again, sizeof(again)) == (int)len);
	FUZZ_CHECK(memcmp(out, again, len) == 0);
	/* the octets after a short ID are not part of it: all else is the input */
	for (size_t i = 0; i < len; i++) {
		bool pad = (i > 46U + o.sender_id_len && i < 54U) ||
			   (i > 54U + o.recipient_id_len && i < 62U);

		FUZZ_CHECK(pad ? out[i] == 0U : out[i] == in[i]);
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size, 0};
	uint8_t first = fuzz_u8(&in), to = (first & 0x7FU) % 5U;
	uint8_t msg[ONRP_OSCORE_PT_MAX + 64U];
	struct onrp_cojp_update u;
	size_t len, pt_len;
	uint8_t *rest = fuzz_take(&in, ONRP_OSCORE_PT_MAX, &pt_len), *dgram;

	refuse = (first & 0x80U) != 0U;
	if (to == 0U) {
		to_member(rest, pt_len, &update0, false, &bind0);
	} else if (to == 1U) {
		struct onrp_oscore_bind bind = {.kid = {0x05}, .kid_len = 1, .piv_len = 1};
		const struct onrp_cojp_update *sent = update_in(rest, pt_len, &u);

		len = fuzz_seal_request(&server, 0, TOKEN, rest, pt_len, msg, sizeof(msg));
		dgram = fuzz_block(msg, len);
		to_member(dgram, len, sent, sent != NULL, &bind);
		free(dgram);
	} else if (to == 2U) {
		to_server(rest, pt_len, 1);
	} else if (to == 3U) {
		struct onrp_coap m;
		bool reads = pt_len > 0U && onrp_coap_decode_body(&m, &rest[1], pt_len - 1U) == 0;

		len = fuzz_seal_response(&member, &bind0, TOKEN, rest, pt_len, msg, sizeof(msg));
		dgram = fuzz_block(msg, len);
		to_server(dgram, len,
			  !reads				 ? -EBADMSG
			  : rest[0] == ONRP_COAP_CHANGED	 ? 0
			  : rest[0] == ONRP_COAP_BAD_REQUEST ? -EACCES
							     : -EBADMSG);
		free(dgram);
	} else {
		record(rest, pt_len);
	}
	free(rest);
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
	/* POST, Uri-Path "j", then the true update's CBOR */
	uint8_t pt[4 + 216] = {ONRP_COAP_POST, 0xB1, 'j', 0xFF};
	const struct onrp_member_state st = {.hold = 1, .seal = 0, .cfg_version = 7};
	uint8_t rec[ONRP_MEMBER_RECORD_MAX];
	int n = onrp_cojp_update_encode(&update0, &pt[4], sizeof(pt) - 4U);

	seed("update", 0, req0, req0_len);
	seed("update-refused", 0x80, req0, req0_len);
	seed("update-plaintext", 1, pt, 4U + (size_t)n);
	seed("answer", 2, resp0, resp0_len);
	seed("answer-plaintext", 3, pt_resp0, sizeof(pt_resp0));
	n = onrp_member_record_export(&server_sent, &st, rec, sizeof(rec));
	seed("record", 4, rec, (size_t)n);
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	setup();
	fuzz_seeds(seeds);
	return 0;
}
