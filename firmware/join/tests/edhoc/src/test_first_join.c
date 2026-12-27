// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A first join (doc/architecture.org K1): fresh key pairs on both sides,
 * both credentials sent by value, accepted on first use; then the
 * failure cases — refused, tampered message_2 / message_3, other suite,
 * a credential shown without its private key.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/edhoc.h>
#include <onrp/join/jrc.h>
#include <onrp/join/pledge.h>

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

/* A connection identifier that is an int is the one octet of that int
 * (RFC 9528 3.3.2). The same int with its value in a second octet is no
 * identifier: refused, not taken as its first octet. */
ZTEST(edhoc_first_join, test_identifier_in_long_form)
{
	static const uint8_t c = 0x01;
	struct onrp_edhoc i, r;
	uint8_t m1[64], m2[256];
	size_t l1, l2;

	zassert_ok(onrp_edhoc_init(&i, true, &node.cfg, &c, 1));
	zassert_ok(onrp_edhoc_msg1(&i, m1, sizeof(m1), &l1));
	zassert_equal(m1[l1 - 1U], 0x01, "C_I is the last item");
	m1[l1 - 1U] = 0x18;
	m1[l1] = 0x01;
	zassert_ok(onrp_edhoc_init(&r, false, &server.cfg, &c, 1));
	zassert_equal(onrp_edhoc_msg2(&r, m1, l1 + 1U, m2, sizeof(m2), &l2), -EBADMSG);
}

/* A device shows another device's credential, without that device's
 * private key (K1). message_3 opens: its key comes from the two ephemeral
 * keys and the Responder's static one. MAC_3 needs the Initiator's static
 * private key (PRK_4e3m from G_IY, RFC 9528 4.1.1.3) and is the proof
 * that says no. */
ZTEST(edhoc_first_join, test_another_private_key)
{
	struct onrp_edhoc i, r;
	uint8_t x[32], y[32], secret[16], salt[8];
	size_t n;

	zassert_ok(onrp_join_p256_keygen(node.sk, x, y)); /* node.cred keeps the old public key */
	zassert_equal(run(&i, &r, 0), -EPERM);
	zassert_equal(server.asked, 1, "message_3 opened: its credential was looked at");
	zassert_false(onrp_edhoc_done(&r));
	zassert_is_null(onrp_edhoc_peer_cred(&r, &n), "no proven credential to keep");
	zassert_equal(onrp_edhoc_oscore(&r, secret, salt), -EBADMSG);
}

/* The same at a join server (jrc.h) that would admit the node. */
static struct {
	struct onrp_jrc jrc;
	struct onrp_jrc_cfg cfg;
	struct onrp_jrc_waiting waiting[ONRP_JRC_PER_PEER];
	unsigned int admitted, failed;
	int err;
} js;

static void admit(void *user, const struct onrp_jrc_node *n, struct onrp_cojp_resp *resp)
{
	ARG_UNUSED(user);
	ARG_UNUSED(n);
	js.admitted++;
	resp->status = ONRP_COJP_OK;
	resp->network_id = 0x12345678U;
	resp->long_rd_id = 0x0101U;
	resp->issued_at = 1764547200U;
	resp->report_interval_s = 300U;
}

static void event(void *user, uint64_t peer, enum onrp_jrc_event ev, int err)
{
	ARG_UNUSED(user);
	ARG_UNUSED(peer);
	if (ev == ONRP_JRC_EV_EDHOC_FAIL) {
		js.failed++;
		js.err = err;
	}
}

/* A join of the pledge at the join server: message_1 to the answer to
 * message_3. The octets of that last answer. */
static size_t join(struct onrp_pledge *p, const struct onrp_pledge_cfg *cfg, unsigned int waits)
{
	uint8_t a[ONRP_COJP_MSG_MAX], b[ONRP_COJP_MSG_MAX];
	size_t la, lb;

	zassert_ok(onrp_pledge_start(p, cfg, 1000, a, sizeof(a), &la));
	zassert_ok(onrp_jrc_rx(&js.jrc, 0, 7, a, la, 1000, b, sizeof(b), &lb));
	zassert_true(lb > 0U, "message_2");
	zassert_equal(onrp_jrc_active(&js.jrc, 1000), waits, "it waits in a place");
	zassert_ok(onrp_pledge_rx(p, b, lb, 1000, a, sizeof(a), &la));
	zassert_true(la > 0U, "message_3 with the Join Request");
	zassert_ok(onrp_jrc_rx(&js.jrc, 0, 7, a, la, 1000, b, sizeof(b), &lb));
	if (lb > 0U) {
		zassert_ok(onrp_pledge_rx(p, b, lb, 1000, a, sizeof(a), &la));
	}
	return lb;
}

ZTEST(edhoc_first_join, test_another_private_key_at_the_join_server)
{
	static const uint8_t eui64[8] = {0x12, 0x85, 0x67, 0x37, 0x87, 0x26, 0xf2, 0xb2};
	uint8_t sk[32], other[32], x[32], y[32], cred[ONRP_EDHOC_CRED_MAX];
	struct onrp_pledge_cfg cfg = {.cred = cred, .kid = eui64, .kid_len = sizeof(eui64),
				      .reply_ms = 60000U, .attempts = 3};
	struct onrp_pledge p;
	int n;

	memset(&js, 0, sizeof(js));
	js.cfg = (struct onrp_jrc_cfg){
		.sk = server.sk, .cred = server.cred, .cred_len = server.cred_len,
		.kid = &server.kid, .kid_len = 1, .admit = admit, .event = event,
		.waiting = js.waiting, .n_waiting = ARRAY_SIZE(js.waiting),
		.unproven_ms = 90000U, .session_ms = 180000U};
	zassert_ok(onrp_jrc_init(&js.jrc, &js.cfg));
	zassert_ok(onrp_join_p256_keygen(sk, x, y));
	n = onrp_edhoc_ccs_build("128567378726f2b2", eui64, sizeof(eui64), x, y, cred, sizeof(cred));
	zassert_true(n > 0);
	cfg.cred_len = (size_t)n;
	zassert_ok(onrp_join_p256_keygen(other, x, y));

	cfg.sk = other; /* the node's credential, somebody else's private key */
	zassert_equal(join(&p, &cfg, 1), 0, "no answer");
	zassert_equal(js.failed, 1);
	zassert_equal(js.err, -EPERM);
	zassert_equal(js.admitted, 0, "admit() was never asked");
	zassert_equal(onrp_jrc_active(&js.jrc, 1000), 0, "no place stays taken");
	zassert_not_equal(onrp_pledge_state(&p), ONRP_PLEDGE_JOINED);

	cfg.sk = sk; /* the node itself, right after */
	zassert_true(join(&p, &cfg, 1) > 0U);
	zassert_equal(onrp_pledge_state(&p), ONRP_PLEDGE_JOINED);
	zassert_equal(js.admitted, 1);
	zassert_equal(js.failed, 1);
	zassert_equal(onrp_jrc_active(&js.jrc, 1000), 0);
}

ZTEST_SUITE(edhoc_first_join, NULL, NULL, before, NULL, NULL);
