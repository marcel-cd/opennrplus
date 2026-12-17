// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A first join (doc/architecture.org K1): fresh key pairs on both sides,
 * both credentials sent by value, accepted on first use; then the
 * failure cases — refused, tampered message_2 / message_3, other suite.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/edhoc.h>

struct side {
	uint8_t sk[32], cred[160];
	size_t cred_len;
	uint8_t kid;
	struct onrp_edhoc_cfg cfg;
	int asked; /* by-value credentials the callback saw */
	bool refuse;
};

static struct side node, server;

/* Trust on first use: take a credential sent by value unless told not to. */
static int tofu(void *user, const struct onrp_edhoc_peer *peer, uint8_t *cred, size_t cap,
		size_t *len)
{
	struct side *s = user;

	if (peer->ccs == NULL) {
		return -ENOENT;
	}
	s->asked++;
	if (s->refuse || peer->ccs_len > cap) {
		return -EPERM;
	}
	memcpy(cred, peer->ccs, peer->ccs_len);
	*len = peer->ccs_len;
	return 0;
}

static void make_side(struct side *s, const char *subject, uint8_t kid)
{
	uint8_t x[32], y[32];
	int n;

	memset(s, 0, sizeof(*s));
	zassert_ok(onrp_join_p256_keygen(s->sk, x, y));
	s->kid = kid;
	n = onrp_edhoc_ccs_build(subject, &s->kid, 1, x, y, s->cred, sizeof(s->cred));
	zassert_true(n > 0);
	s->cred_len = (size_t)n;
	s->cfg = (struct onrp_edhoc_cfg){.sk = s->sk, .cred = s->cred, .cred_len = s->cred_len,
					 .kid = &s->kid, .kid_len = 1, .by_value = true,
					 .peer_cred = tofu, .user = s};
}

static void before(void *f)
{
	ARG_UNUSED(f);
	zassert_ok(onrp_join_crypto_init());
	make_side(&node, "128567378726f2b2", 0x05);
	make_side(&server, "network", 0x06);
}

/* message_1 .. message_3 between the two; the last error, or 0. */
static int run(struct onrp_edhoc *i, struct onrp_edhoc *r, int tamper)
{
	static const uint8_t c_i = 0x01, c_r = 0x02;
	uint8_t m1[64], m2[256], m3[256];
	size_t l1, l2, l3;
	int err;

	zassert_ok(onrp_edhoc_init(i, true, &node.cfg, &c_i, 1));
	zassert_ok(onrp_edhoc_init(r, false, &server.cfg, &c_r, 1));
	zassert_ok(onrp_edhoc_msg1(i, m1, sizeof(m1), &l1));
	err = onrp_edhoc_msg2(r, m1, l1, m2, sizeof(m2), &l2);
	if (err) {
		return err;
	}
	if (tamper == 2) {
		m2[l2 - 1] ^= 0x01; /* the last octet of MAC_2 */
	}
	err = onrp_edhoc_msg3(i, m2, l2, m3, sizeof(m3), &l3);
	if (err) {
		return err;
	}
	if (tamper == 3) {
		m3[l3 - 1] ^= 0x01; /* the AEAD tag */
	}
	return onrp_edhoc_finish(r, m3, l3);
}

ZTEST(edhoc_first_join, test_by_value)
{
	struct onrp_edhoc i, r;
	uint8_t s1[16], s2[16], t1[8], t2[8];
	const uint8_t *c;
	size_t n;

	zassert_ok(run(&i, &r, 0));
	zassert_true(onrp_edhoc_done(&i) && onrp_edhoc_done(&r));
	zassert_equal(node.asked, 1);
	zassert_equal(server.asked, 1);
	zassert_ok(onrp_edhoc_oscore(&i, s1, t1));
	zassert_ok(onrp_edhoc_oscore(&r, s2, t2));
	zassert_mem_equal(s1, s2, 16);
	zassert_mem_equal(t1, t2, 8);
	/* Each side now holds the other's proven credential, to pin. */
	c = onrp_edhoc_peer_cred(&r, &n);
	zassert_equal(n, node.cred_len);
	zassert_mem_equal(c, node.cred, n);
	c = onrp_edhoc_peer_cred(&i, &n);
	zassert_equal(n, server.cred_len);
	zassert_mem_equal(c, server.cred, n);
}

ZTEST(edhoc_first_join, test_refused)
{
	struct onrp_edhoc i, r;

	server.refuse = true;
	zassert_equal(run(&i, &r, 0), -EPERM);
	zassert_false(onrp_edhoc_done(&r));
}

ZTEST(edhoc_first_join, test_tampered)
{
	struct onrp_edhoc i, r;

	zassert_equal(run(&i, &r, 2), -EPERM);
	zassert_false(onrp_edhoc_done(&i));
	zassert_equal(run(&i, &r, 3), -EPERM);
	zassert_false(onrp_edhoc_done(&r));
}

ZTEST(edhoc_first_join, test_other_suite)
{
	static const uint8_t suite0 = 0x00, c = 0x01;
	struct onrp_edhoc i, r;
	uint8_t m1[64], m2[256];
	size_t l1, l2;

	zassert_ok(onrp_edhoc_init(&i, true, &node.cfg, &c, 1));
	onrp_edhoc_set_suites(&i, &suite0, 1);
	zassert_ok(onrp_edhoc_msg1(&i, m1, sizeof(m1), &l1));
	zassert_ok(onrp_edhoc_init(&r, false, &server.cfg, &c, 1));
	zassert_equal(onrp_edhoc_msg2(&r, m1, l1, m2, sizeof(m2), &l2), -ENOTSUP);
}

ZTEST_SUITE(edhoc_first_join, NULL, NULL, before, NULL, NULL);
