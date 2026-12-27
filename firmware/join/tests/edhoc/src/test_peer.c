// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The tests' own EDHOC endpoint (peer.h) against RFC 9529 trace 2: with
 * the trace's keys it makes the trace's three messages byte for byte and
 * the same keys, in both roles. So what test_ead.c lets it send is what
 * an endpoint that follows RFC 9528 sends. The trace has no external
 * authorization data, like every trace of RFC 9529 (each EAD field there
 * is 0 octets long): where EAD goes comes from the text of RFC 9528
 * 5.2.1, 5.3.2 and 5.4.2 alone.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/crypto.h>

#include "peer.h"
#include "rfc9529_trace2.h"

/* ID_CRED by kid: the compact form in a PLAINTEXT, {4: h'kid'} in a MAC. */
static const uint8_t ID_I[] = {0x2b}, IDMAP_I[] = {0xa1, 0x04, 0x41, 0x2b};
static const uint8_t ID_R[] = {0x32}, IDMAP_R[] = {0xa1, 0x04, 0x41, 0x32};
static const uint8_t SUITES_6_2[] = {0x82, 0x06, 0x02};

static const struct peer_side side_i = {
	.cred = T2_CRED_I, .cred_len = sizeof(T2_CRED_I), .id = ID_I, .id_len = sizeof(ID_I),
	.idmap = IDMAP_I, .idmap_len = sizeof(IDMAP_I), .x = T2_PK_I_X, .y = T2_PK_I_Y};
static const struct peer_side side_r = {
	.cred = T2_CRED_R, .cred_len = sizeof(T2_CRED_R), .id = ID_R, .id_len = sizeof(ID_R),
	.idmap = IDMAP_R, .idmap_len = sizeof(IDMAP_R), .x = T2_PK_R_X, .y = T2_PK_R_Y};

static void *setup(void)
{
	zassert_ok(onrp_join_crypto_init());
	return NULL;
}

ZTEST(edhoc_peer, test_initiator)
{
	struct peer p = {.own = &side_i, .other = &side_r, .sk = T2_SK_I, .c_own = 0x37};
	uint8_t out[128], secret[16];
	size_t len;

	memcpy(p.eph, T2_X, sizeof(p.eph));
	zassert_ok(peer_msg1(&p, SUITES_6_2, sizeof(SUITES_6_2), NULL, 0, out, sizeof(out), &len));
	zassert_equal(len, sizeof(T2_MESSAGE_1));
	zassert_mem_equal(out, T2_MESSAGE_1, len);
	zassert_ok(peer_msg3(&p, T2_MESSAGE_2, sizeof(T2_MESSAGE_2), NULL, out, sizeof(out), &len));
	zassert_equal(len, sizeof(T2_MESSAGE_3));
	zassert_mem_equal(out, T2_MESSAGE_3, len);
	zassert_mem_equal(p.prk_out, T2_PRK_OUT, 32);
	zassert_ok(peer_oscore_secret(&p, secret));
	zassert_mem_equal(secret, T2_OSCORE_SECRET, 16);
}

ZTEST(edhoc_peer, test_responder)
{
	struct peer p = {.own = &side_r, .other = &side_i, .sk = T2_SK_R, .c_own = 0x27};
	uint8_t out[128], secret[16];
	size_t len;

	memcpy(p.eph, T2_Y, sizeof(p.eph));
	zassert_ok(peer_msg2(&p, T2_MESSAGE_1, sizeof(T2_MESSAGE_1), NULL, out, sizeof(out), &len));
	zassert_equal(len, sizeof(T2_MESSAGE_2));
	zassert_mem_equal(out, T2_MESSAGE_2, len);
	zassert_ok(peer_finish(&p, T2_MESSAGE_3, sizeof(T2_MESSAGE_3)));
	zassert_mem_equal(p.prk_out, T2_PRK_OUT, 32);
	zassert_ok(peer_oscore_secret(&p, secret));
	zassert_mem_equal(secret, T2_OSCORE_SECRET, 16);
}

/* It refuses what the other side did not have to send: one octet of the
 * trace's MAC_2 and of its message_3 changed. */
ZTEST(edhoc_peer, test_refuses)
{
	struct peer i = {.own = &side_i, .other = &side_r, .sk = T2_SK_I, .c_own = 0x37};
	struct peer r = {.own = &side_r, .other = &side_i, .sk = T2_SK_R, .c_own = 0x27};
	uint8_t msg[128], out[128];
	size_t len;

	memcpy(i.eph, T2_X, sizeof(i.eph));
	zassert_ok(peer_msg1(&i, SUITES_6_2, sizeof(SUITES_6_2), NULL, 0, out, sizeof(out), &len));
	memcpy(msg, T2_MESSAGE_2, sizeof(T2_MESSAGE_2));
	msg[sizeof(T2_MESSAGE_2) - 1U] ^= 0x01;
	zassert_equal(peer_msg3(&i, msg, sizeof(T2_MESSAGE_2), NULL, out, sizeof(out), &len),
		      -EPERM);

	memcpy(r.eph, T2_Y, sizeof(r.eph));
	zassert_ok(peer_msg2(&r, T2_MESSAGE_1, sizeof(T2_MESSAGE_1), NULL, out, sizeof(out), &len));
	memcpy(msg, T2_MESSAGE_3, sizeof(T2_MESSAGE_3));
	msg[sizeof(T2_MESSAGE_3) - 1U] ^= 0x01;
	zassert_equal(peer_finish(&r, msg, sizeof(T2_MESSAGE_3)), -EPERM);
}

ZTEST_SUITE(edhoc_peer, NULL, setup, NULL, NULL, NULL);
