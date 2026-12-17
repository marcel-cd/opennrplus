// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * EDHOC against RFC 9529 trace 2 (method 3, suite 2, kid): both roles
 * with the trace's keys must produce its messages byte for byte and the
 * same OSCORE parameters.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/edhoc.h>

#include "rfc9529_trace2.h"

static const uint8_t KID_I = 0x2b, KID_R = 0x32;
static const uint8_t SUITES_6_2[] = {0x82, 0x06, 0x02};

/* By kid only: the trace's two credentials. */
static int trace_cred(void *user, const struct onrp_edhoc_peer *peer, uint8_t *cred, size_t cap,
		      size_t *len)
{
	ARG_UNUSED(user);
	if (peer->kid == NULL || peer->kid_len != 1U) {
		return -EPERM;
	}
	const uint8_t *c = peer->kid[0] == KID_I ? T2_CRED_I : peer->kid[0] == KID_R ? T2_CRED_R : NULL;
	size_t n = c == T2_CRED_I ? sizeof(T2_CRED_I) : sizeof(T2_CRED_R);

	if (c == NULL || n > cap) {
		return -ENOENT;
	}
	memcpy(cred, c, n);
	*len = n;
	return 0;
}

static const struct onrp_edhoc_cfg cfg_i = {
	.sk = T2_SK_I, .cred = T2_CRED_I, .cred_len = sizeof(T2_CRED_I),
	.kid = &KID_I, .kid_len = 1, .peer_cred = trace_cred};
static const struct onrp_edhoc_cfg cfg_r = {
	.sk = T2_SK_R, .cred = T2_CRED_R, .cred_len = sizeof(T2_CRED_R),
	.kid = &KID_R, .kid_len = 1, .peer_cred = trace_cred};

static void *setup(void)
{
	zassert_ok(onrp_join_crypto_init());
	return NULL;
}

ZTEST(edhoc_trace, test_ccs)
{
	uint8_t out[160], x[32], y[32];
	const uint8_t *kid;
	size_t kid_len;
	int n = onrp_edhoc_ccs_build("example.edu", &KID_R, 1, T2_PK_R_X, T2_PK_R_Y, out,
				     sizeof(out));

	zassert_equal(n, sizeof(T2_CRED_R));
	zassert_mem_equal(out, T2_CRED_R, sizeof(T2_CRED_R));
	zassert_ok(onrp_edhoc_ccs_parse(T2_CRED_I, sizeof(T2_CRED_I), x, y, &kid, &kid_len));
	zassert_mem_equal(x, T2_PK_I_X, 32);
	zassert_mem_equal(y, T2_PK_I_Y, 32);
	zassert_equal(kid_len, 1);
	zassert_equal(kid[0], KID_I);
}

ZTEST(edhoc_trace, test_fingerprint)
{
	/* SHA-256(x || y) of the Responder's trace key, first 16 octets
	 * (computed with Python's hashlib). */
	static const uint8_t want[16] = {0x32, 0x63, 0xd2, 0xd6, 0x66, 0x36, 0xfe, 0x5e, 0x99, 0x70, 0xb9, 0x3c, 0x94, 0x40, 0x47, 0x6d};
	uint8_t fp[16];

	zassert_ok(onrp_edhoc_fingerprint(T2_PK_R_X, T2_PK_R_Y, fp));
	zassert_mem_equal(fp, want, 16);
}

ZTEST(edhoc_trace, test_responder)
{
	struct onrp_edhoc e;
	uint8_t out[128], secret[16], salt[8];
	size_t len;
	const uint8_t c_r = 0x27, *cid;

	zassert_ok(onrp_edhoc_init(&e, false, &cfg_r, &c_r, 1));
	onrp_edhoc_set_ephemeral(&e, T2_Y);
	zassert_ok(onrp_edhoc_msg2(&e, T2_MESSAGE_1, sizeof(T2_MESSAGE_1), out, sizeof(out), &len));
	zassert_equal(len, sizeof(T2_MESSAGE_2));
	zassert_mem_equal(out, T2_MESSAGE_2, len);
	zassert_ok(onrp_edhoc_finish(&e, T2_MESSAGE_3, sizeof(T2_MESSAGE_3)));
	zassert_true(onrp_edhoc_done(&e));
	zassert_mem_equal(e.prk_out, T2_PRK_OUT, 32);
	zassert_ok(onrp_edhoc_oscore(&e, secret, salt));
	zassert_mem_equal(secret, T2_OSCORE_SECRET, 16);
	zassert_mem_equal(salt, T2_OSCORE_SALT, 8);
	cid = onrp_edhoc_peer_cid(&e, &len);
	zassert_equal(len, 1);
	zassert_equal(cid[0], T2_OSCORE_SERVER_SID[0]); /* the Responder sends with C_I */
}

ZTEST(edhoc_trace, test_initiator)
{
	struct onrp_edhoc e;
	uint8_t out[128], secret[16], salt[8];
	size_t len;
	const uint8_t c_i = 0x37, *cid;

	zassert_ok(onrp_edhoc_init(&e, true, &cfg_i, &c_i, 1));
	onrp_edhoc_set_ephemeral(&e, T2_X);
	onrp_edhoc_set_suites(&e, SUITES_6_2, sizeof(SUITES_6_2));
	zassert_ok(onrp_edhoc_msg1(&e, out, sizeof(out), &len));
	zassert_equal(len, sizeof(T2_MESSAGE_1));
	zassert_mem_equal(out, T2_MESSAGE_1, len);
	zassert_ok(onrp_edhoc_msg3(&e, T2_MESSAGE_2, sizeof(T2_MESSAGE_2), out, sizeof(out), &len));
	zassert_equal(len, sizeof(T2_MESSAGE_3));
	zassert_mem_equal(out, T2_MESSAGE_3, len);
	zassert_mem_equal(e.prk_out, T2_PRK_OUT, 32);
	zassert_ok(onrp_edhoc_oscore(&e, secret, salt));
	zassert_mem_equal(secret, T2_OSCORE_SECRET, 16);
	zassert_mem_equal(salt, T2_OSCORE_SALT, 8);
	cid = onrp_edhoc_peer_cid(&e, &len);
	zassert_equal(len, 1);
	zassert_equal(cid[0], T2_OSCORE_CLIENT_SID[0]); /* the Initiator sends with C_R */
}

ZTEST(edhoc_trace, test_unknown_kid)
{
	static const uint8_t other = 0x01;
	const struct onrp_edhoc_cfg cfg = {.sk = T2_SK_I, .cred = T2_CRED_I,
					   .cred_len = sizeof(T2_CRED_I), .kid = &other,
					   .kid_len = 1, .peer_cred = trace_cred};
	struct onrp_edhoc e;
	uint8_t out[128];
	size_t len;
	const uint8_t c_r = 0x27;

	/* The responder gets through message_2; message_3 then names the
	 * Initiator by a kid nobody knows. */
	zassert_ok(onrp_edhoc_init(&e, false, &cfg_r, &c_r, 1));
	onrp_edhoc_set_ephemeral(&e, T2_Y);
	zassert_ok(onrp_edhoc_msg2(&e, T2_MESSAGE_1, sizeof(T2_MESSAGE_1), out, sizeof(out), &len));

	struct onrp_edhoc i;
	const uint8_t c_i = 0x37;
	uint8_t m3[64];

	zassert_ok(onrp_edhoc_init(&i, true, &cfg, &c_i, 1));
	onrp_edhoc_set_ephemeral(&i, T2_X);
	onrp_edhoc_set_suites(&i, SUITES_6_2, sizeof(SUITES_6_2));
	zassert_ok(onrp_edhoc_msg1(&i, m3, sizeof(m3), &len));
	zassert_ok(onrp_edhoc_msg3(&i, out, sizeof(T2_MESSAGE_2), m3, sizeof(m3), &len));
	zassert_equal(onrp_edhoc_finish(&e, m3, len), -EPERM);
	zassert_false(onrp_edhoc_done(&e));
}

ZTEST_SUITE(edhoc_trace, NULL, setup, NULL, NULL, NULL);
