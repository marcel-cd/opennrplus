// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* two_sides.h */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "two_sides.h"

#define C_LIB  0x03 /* connection identifiers: ints as CBOR */
#define C_PEER 0x0e

struct who node, net, big;
static struct who *const everybody[] = {&node, &net, &big};

/* The library's side takes the three credentials, by value or by kid. */
static int known(void *user, const struct onrp_edhoc_peer *peer, uint8_t *cred, size_t cap,
		 size_t *len)
{
	ARG_UNUSED(user);
	for (size_t i = 0; i < ARRAY_SIZE(everybody); i++) {
		const struct who *w = everybody[i];
		bool it = peer->ccs != NULL ? peer->ccs_len == w->cred_len &&
						      memcmp(peer->ccs, w->cred, w->cred_len) == 0
					    : peer->kid_len == 1U && peer->kid[0] == w->kid;

		if (it && w->cred_len <= cap) {
			memcpy(cred, w->cred, w->cred_len);
			*len = w->cred_len;
			return 0;
		}
	}
	return -ENOENT;
}

static void make_who(struct who *w, const char *subject, uint8_t kid)
{
	int n;

	memset(w, 0, sizeof(*w));
	zassert_ok(onrp_join_p256_keygen(w->sk, w->x, w->y));
	w->kid = kid; /* an int as CBOR: its own compact form */
	n = onrp_edhoc_ccs_build(subject, &w->kid, 1, w->x, w->y, w->cred, sizeof(w->cred));
	zassert_true(n > 0);
	w->cred_len = (size_t)n;
	w->id_value[0] = 0xa1;
	w->id_value[1] = 0x0e;
	memcpy(&w->id_value[2], w->cred, w->cred_len);
	w->id_kid[0] = 0xa1;
	w->id_kid[1] = 0x04;
	w->id_kid[2] = 0x41;
	w->id_kid[3] = kid;
	w->by_value = (struct peer_side){
		.cred = w->cred, .cred_len = w->cred_len, .id = w->id_value,
		.id_len = 2U + w->cred_len, .idmap = w->id_value, .idmap_len = 2U + w->cred_len,
		.x = w->x, .y = w->y};
	w->by_kid = (struct peer_side){
		.cred = w->cred, .cred_len = w->cred_len, .id = &w->kid, .id_len = 1,
		.idmap = w->id_kid, .idmap_len = sizeof(w->id_kid), .x = w->x, .y = w->y};
	w->cfg = (struct onrp_edhoc_cfg){.sk = w->sk, .cred = w->cred, .cred_len = w->cred_len,
					 .kid = &w->kid, .kid_len = 1, .by_value = true,
					 .peer_cred = known};
}

void two_sides_make(void)
{
	static char subject[76];

	zassert_ok(onrp_join_crypto_init());
	make_who(&node, "128567378726f2b2", 0x05);
	make_who(&net, "network", 0x06);
	memset(subject, 's', sizeof(subject) - 1U);
	make_who(&big, subject, 0x0a);
	zassert_equal(big.cred_len, ONRP_EDHOC_CRED_MAX);
}

static void make_peer(struct peer *p, const struct who *own, const struct peer_side *as,
		      const struct who *lib)
{
	uint8_t x[32], y[32];

	memset(p, 0, sizeof(*p));
	p->own = as;
	p->other = &lib->by_value;
	p->sk = own->sk;
	p->c_own = C_PEER;
	zassert_ok(onrp_join_p256_keygen(p->eph, x, y));
}

int to_responder(struct onrp_edhoc *r, struct peer *p, const struct who *own,
		 const struct peer_side *as, const struct peer_ead *ead1,
		 const struct peer_ead *ead3)
{
	static const uint8_t suite = ONRP_EDHOC_SUITE, c_r = C_LIB;
	uint8_t m1[320], m2[256], m3[320];
	size_t l1, l2, l3;
	int err;

	make_peer(p, own, as, &net);
	zassert_ok(onrp_edhoc_init(r, false, &net.cfg, &c_r, 1));
	zassert_ok(peer_msg1(p, &suite, 1, ead1 ? ead1->p : NULL, ead1 ? ead1->len : 0U, m1,
			     sizeof(m1), &l1));
	err = onrp_edhoc_msg2(r, m1, l1, m2, sizeof(m2), &l2);
	if (err) {
		return err;
	}
	zassert_ok(peer_msg3(p, m2, l2, ead3, m3, sizeof(m3), &l3), "EAD_1 is in TH_2");
	return onrp_edhoc_finish(r, m3, l3);
}

int to_initiator(struct onrp_edhoc *i, struct peer *p, const struct who *own,
		 const struct peer_side *as, const struct peer_ead *ead2)
{
	static const uint8_t c_i = C_LIB;
	uint8_t m1[64], m2[320], m3[256];
	size_t l1, l2, l3;
	int err;

	make_peer(p, own, as, &node);
	zassert_ok(onrp_edhoc_init(i, true, &node.cfg, &c_i, 1));
	zassert_ok(onrp_edhoc_msg1(i, m1, sizeof(m1), &l1));
	zassert_ok(peer_msg2(p, m1, l1, ead2, m2, sizeof(m2), &l2));
	err = onrp_edhoc_msg3(i, m2, l2, m3, sizeof(m3), &l3);
	if (err) {
		return err;
	}
	zassert_ok(peer_finish(p, m3, l3), "EAD_2 is in TH_3, and TH_3 in message_3");
	return 0;
}

void same_keys(const struct onrp_edhoc *e, const struct peer *p, const struct who *is)
{
	uint8_t a[16], b[16], salt[8];
	const uint8_t *cred;
	size_t n;

	zassert_true(onrp_edhoc_done(e));
	zassert_ok(onrp_edhoc_oscore(e, a, salt));
	zassert_ok(peer_oscore_secret(p, b));
	zassert_mem_equal(a, b, sizeof(a));
	cred = onrp_edhoc_peer_cred(e, &n);
	zassert_equal(n, is->cred_len);
	zassert_mem_equal(cred, is->cred, n);
}

void nothing_kept(const struct onrp_edhoc *e)
{
	static const uint8_t zero[32];
	struct onrp_edhoc_half half;
	uint8_t secret[16], salt[8];
	size_t n;

	zassert_false(onrp_edhoc_done(e));
	zassert_is_null(onrp_edhoc_peer_cred(e, &n));
	zassert_equal(onrp_edhoc_oscore(e, secret, salt), -EBADMSG);
	zassert_equal(onrp_edhoc_save(e, &half), -EBADMSG);
	zassert_mem_equal(e->eph_sk, zero, 32);
	zassert_mem_equal(e->prk_2e, zero, 32);
	zassert_mem_equal(e->prk_3e2m, zero, 32);
	zassert_mem_equal(e->prk_4e3m, zero, 32);
}
