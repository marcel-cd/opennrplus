// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join end to end (doc/join/protocol.org): a first join with trust
 * on first use both ways, a rejoin with the pinned key, another
 * network's key refused, pending then ok, refused.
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

ZTEST(join_flow, test_first_join)
{
	const struct onrp_cojp_resp *r;
	uint8_t x[32], y[32];
	unsigned int k = join(&node, &net, 7, 1000, 0);

	TC_PRINT("message_1 %zu, message_2 %zu, message_3 + Join Request %zu, Join Response %zu "
		 "octets\n", carried[0], carried[1], carried[2], carried[3]);
	zassert_equal(k, 4);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOINED);
	r = onrp_pledge_response(&node.p);
	zassert_equal(r->network_id, 0x12345678U);
	zassert_equal(r->long_rd_id, 0x0101U);
	zassert_equal(r->report_interval_s, 300U);
	zassert_equal(r->mac_cipher_key[15], 0x22);
	/* the pledge learnt the network's key, the join server the node's */
	zassert_ok(onrp_pledge_network_key(&node.p, x, y));
	zassert_mem_equal(x, net.x, 32);
	zassert_mem_equal(y, net.y, 32);
	zassert_equal(net.calls, 1);
	zassert_mem_equal(net.last.eui64, node.eui64, 8);
	zassert_mem_equal(net.last.x, node.x, 32);
	zassert_mem_equal(net.last.y, node.y, 32);
	zassert_equal(net.last.hw_model, 64);
	zassert_equal(net.last.peer, 7);
	zassert_false(net.last.again);
	zassert_equal(onrp_jrc_active(&net.jrc, 1000), 0, "the session ends with ok");
	/* the sizes the radio carries (doc/join/protocol.org) */
	zassert_true(carried[0] <= 64 && carried[1] <= 180 && carried[2] <= 180 &&
		     carried[3] <= 100);
}

ZTEST(join_flow, test_rejoin_pinned)
{
	uint8_t x[32], y[32];

	join(&node, &net, 7, 1000, 0);
	zassert_ok(onrp_pledge_network_key(&node.p, x, y));
	node.cfg.pin_x = x;
	node.cfg.pin_y = y;
	join(&node, &net, 7, 5000, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOINED);
	zassert_equal(net.calls, 2);
}

ZTEST(join_flow, test_other_network)
{
	uint8_t x[32], y[32], sk[32];

	zassert_ok(onrp_join_p256_keygen(sk, x, y));
	node.cfg.pin_x = x;
	node.cfg.pin_y = y;
	zassert_equal(join(&node, &net, 7, 1000, 0), 2, "message_1 and message_2, no more");
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_FAILED);
	zassert_equal(onrp_pledge_error(&node.p), -EACCES);
	zassert_equal(net.calls, 0);
}

ZTEST(join_flow, test_pending_then_ok)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len;
	uint32_t due;

	net.verdict[0] = ONRP_COJP_PENDING;
	net.n_verdict = 1;
	join(&node, &net, 7, 1000, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_PENDING);
	zassert_equal(onrp_pledge_response(&node.p)->retry_after_s, 30);
	due = onrp_pledge_due(&node.p);
	zassert_equal(due, 31000);
	zassert_equal(onrp_jrc_active(&net.jrc, 1000), 1, "the context stays while pending");

	zassert_ok(onrp_pledge_tick(&node.p, due - 1, m, sizeof(m), &len));
	zassert_equal(len, 0, "not yet");
	zassert_ok(onrp_pledge_tick(&node.p, due, m, sizeof(m), &len));
	zassert_true(len > 0);
	TC_PRINT("Join Request again: %zu octets\n", len);
	zassert_equal(carry(&node, &net, 7, due, m, len, 0), 2);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOINED);
	zassert_equal(net.calls, 2);
	zassert_true(net.last.again);
	zassert_equal(onrp_jrc_active(&net.jrc, due), 0);
}

ZTEST(join_flow, test_pending_retry_after_capped)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len;
	uint32_t now = 0xFFFF8000U, due;

	/* 0xB0000000 * 1000 wraps uint32_t to 0x80000000 (INT32_MIN), which
	 * deadlocks signed ms comparisons unless retry_after_s is capped. */
	net.verdict[0] = ONRP_COJP_PENDING;
	net.n_verdict = 1;
	net.retry_after_s = 0xB0000000U;
	join(&node, &net, 7, now, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_PENDING);
	due = onrp_pledge_due(&node.p);
	zassert_equal(due, now + ONRP_PLEDGE_RETRY_MAX_S * 1000U);
	zassert_true((int32_t)(due - now) > 0);

	zassert_ok(onrp_pledge_tick(&node.p, now, m, sizeof(m), &len));
	zassert_equal(len, 0);
	zassert_ok(onrp_pledge_tick(&node.p, due - 1U, m, sizeof(m), &len));
	zassert_equal(len, 0);
	zassert_ok(onrp_pledge_tick(&node.p, due, m, sizeof(m), &len));
	zassert_true(len > 0U);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOIN);

	/* The join server's pending session timed out meanwhile; the next
	 * EDHOC run completes the join. */
	zassert_equal(carry(&node, &net, 7, due, m, len, 0), 1);
	zassert_ok(onrp_pledge_tick(&node.p, due + REPLY_MS, m, sizeof(m), &len));
	zassert_true(len > 0U);
	zassert_equal(carry(&node, &net, 7, due + REPLY_MS, m, len, 0), 4);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOINED);
}

ZTEST(join_flow, test_refused)
{
	net.verdict[0] = ONRP_COJP_BLOCKED;
	net.n_verdict = 1;
	join(&node, &net, 7, 1000, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_REFUSED);
	zassert_str_equal(onrp_pledge_response(&node.p)->reason, "another key");
	zassert_equal(onrp_jrc_active(&net.jrc, 1000), 0);
}

ZTEST(join_flow, test_two_pledges)
{
	static struct node other;

	make_node(&other, 0xc3);
	join(&node, &net, 7, 1000, 0);
	join(&other, &net, 8, 1000, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOINED);
	zassert_equal(onrp_pledge_state(&other.p), ONRP_PLEDGE_JOINED);
	zassert_mem_equal(net.last.eui64, other.eui64, 8);
}

ZTEST_SUITE(join_flow, NULL, NULL, before, NULL, NULL);
