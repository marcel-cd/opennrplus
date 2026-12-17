// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join when things go wrong: a lost message_2, no answer at all,
 * all sessions busy, messages from nowhere, a tampered message_3, a
 * replayed Join Request, an answer to another exchange.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "harness.h"

static struct net net;
static struct node node;

static void before(void *f)
{
	ARG_UNUSED(f);
	zassert_ok(onrp_join_crypto_init());
	make_net(&net);
	make_node(&node, 0xb2);
}

ZTEST(join_fail, test_lost_message_2)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len;

	zassert_equal(join(&node, &net, 7, 1000, 1U << 1), 1);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_EDHOC);
	zassert_ok(onrp_pledge_tick(&node.p, 1000 + REPLY_MS, m, sizeof(m), &len));
	zassert_true(len > 0, "message_1 again");
	carry(&node, &net, 7, 1000 + REPLY_MS, m, len, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOINED);
}

ZTEST(join_fail, test_lost_join_response)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len;

	zassert_equal(join(&node, &net, 7, 1000, 1U << 3), 3);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOIN);
	zassert_ok(onrp_pledge_tick(&node.p, 1000 + REPLY_MS, m, sizeof(m), &len));
	carry(&node, &net, 7, 1000 + REPLY_MS, m, len, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOINED);
	zassert_equal(net.calls, 2, "admitted again: the same node, the same key");
}

ZTEST(join_fail, test_no_answer)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len;
	uint32_t now = 1000;

	zassert_ok(onrp_pledge_start(&node.p, &node.cfg, now, m, sizeof(m), &len));
	for (unsigned int i = 1; i < ATTEMPTS; i++) {
		now += REPLY_MS;
		zassert_ok(onrp_pledge_tick(&node.p, now, m, sizeof(m), &len));
		zassert_true(len > 0);
	}
	now += REPLY_MS;
	zassert_ok(onrp_pledge_tick(&node.p, now, m, sizeof(m), &len));
	zassert_equal(len, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_FAILED);
	zassert_equal(onrp_pledge_error(&node.p), -ETIMEDOUT);
}

ZTEST(join_fail, test_busy)
{
	static struct node d[ONRP_JRC_SESSIONS + 1U];

	for (unsigned int i = 0; i < ONRP_JRC_SESSIONS; i++) {
		make_node(&d[i], (uint8_t)i);
		zassert_equal(join(&d[i], &net, 100 + i, 1000, 1U << 2), 2, "stopped after message_2");
	}
	make_node(&d[ONRP_JRC_SESSIONS], 0x99);
	zassert_equal(join(&d[ONRP_JRC_SESSIONS], &net, 200, 2000, 0), 1, "no answer");
	zassert_equal(net.events[ONRP_JRC_EV_BUSY], 1);
	zassert_equal(join(&d[ONRP_JRC_SESSIONS], &net, 200, 1000 + SESSION_MS, 0), 4,
		      "served once the old sessions ran out");
	zassert_equal(onrp_pledge_state(&d[ONRP_JRC_SESSIONS].p), ONRP_PLEDGE_JOINED);
}

/* message_3 + Join Request of a pledge, kept instead of carried. */
static size_t comb(uint8_t *m, size_t cap, uint64_t peer)
{
	uint8_t m1[ONRP_COJP_MSG_MAX], m2[ONRP_COJP_MSG_MAX];
	size_t l1, l2, l3;

	zassert_ok(onrp_pledge_start(&node.p, &node.cfg, 1000, m1, sizeof(m1), &l1));
	zassert_ok(onrp_jrc_rx(&net.jrc, peer, m1, l1, 1000, m2, sizeof(m2), &l2));
	zassert_ok(onrp_pledge_rx(&node.p, m2, l2, 1000, m, cap, &l3));
	zassert_true(l3 > 0);
	return l3;
}

ZTEST(join_fail, test_stray)
{
	uint8_t m[ONRP_COJP_MSG_MAX], out[ONRP_COJP_MSG_MAX];
	size_t len = comb(m, sizeof(m), 7), n;

	zassert_ok(onrp_jrc_rx(&net.jrc, 8, m, len, 1000, out, sizeof(out), &n));
	zassert_equal(n, 0, "another peer: no session");
	zassert_equal(net.events[ONRP_JRC_EV_STRAY], 1);
	zassert_ok(onrp_jrc_rx(&net.jrc, 7, (const uint8_t *)"\x40\x01", 2, 1000, out,
			       sizeof(out), &n));
	zassert_equal(n, 0, "garbled");
	zassert_equal(net.events[ONRP_JRC_EV_STRAY], 2);
}

ZTEST(join_fail, test_tampered_message_3)
{
	uint8_t m[ONRP_COJP_MSG_MAX], out[ONRP_COJP_MSG_MAX];
	size_t len = comb(m, sizeof(m), 7), n;
	struct onrp_coap c;

	zassert_ok(onrp_coap_decode(&c, m, len));
	m[len - c.payload_len + 10] ^= 0x01; /* inside CIPHERTEXT_3 */
	zassert_ok(onrp_jrc_rx(&net.jrc, 7, m, len, 1000, out, sizeof(out), &n));
	zassert_equal(n, 0);
	zassert_equal(net.events[ONRP_JRC_EV_EDHOC_FAIL], 1);
	zassert_equal(net.calls, 0);
	zassert_equal(onrp_jrc_active(&net.jrc, 1000), 0);
}

ZTEST(join_fail, test_replayed_request)
{
	uint8_t m[ONRP_COJP_MSG_MAX], out[ONRP_COJP_MSG_MAX];
	size_t len, n;

	net.verdict[0] = ONRP_COJP_PENDING;
	net.verdict[1] = ONRP_COJP_PENDING;
	net.n_verdict = 2;
	join(&node, &net, 7, 1000, 0);
	zassert_ok(onrp_pledge_tick(&node.p, 31000, m, sizeof(m), &len));
	carry(&node, &net, 7, 31000, m, len, 0);
	zassert_equal(net.calls, 2);
	zassert_ok(onrp_jrc_rx(&net.jrc, 7, m, len, 32000, out, sizeof(out), &n));
	zassert_equal(n, 0, "the same Join Request again: a replay");
	zassert_equal(net.calls, 2);
}

ZTEST(join_fail, test_other_token)
{
	uint8_t m[ONRP_COJP_MSG_MAX], m2[ONRP_COJP_MSG_MAX], out[ONRP_COJP_MSG_MAX];
	size_t len, l2, n;

	zassert_ok(onrp_pledge_start(&node.p, &node.cfg, 1000, m, sizeof(m), &len));
	zassert_ok(onrp_jrc_rx(&net.jrc, 7, m, len, 1000, m2, sizeof(m2), &l2));
	m2[4] ^= 0xFF; /* the token's first octet */
	zassert_ok(onrp_pledge_rx(&node.p, m2, l2, 1000, out, sizeof(out), &n));
	zassert_equal(n, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_EDHOC);
}

ZTEST_SUITE(join_fail, NULL, NULL, before, NULL, NULL);
