// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a stranger on a join link may cost the sink (rule J1; net_reasm.c,
 * net_flow.c): the first segments of messages it never finishes, one
 * device after the other, each with a member's or a new Long RD ID. The
 * members' long messages arrive all the same, their flows stay.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "net_priv.h"
#include "net_test.h"

/* Segment 0 or 1 of a message of len octets from src to the backend. */
static int part(struct onrp_net *to, uint32_t src, uint16_t ep, uint16_t sn, size_t len, int i,
		bool join, uint32_t t, struct onrp_net_rx *rx)
{
	static struct onrp_net p;
	uint8_t pay[ONRP_NET_SDU_SHORT], b[ONRP_NET_SDU_SHORT + 40U];
	size_t taken, off = 0;
	int k = 0;

	memset(pay, 0x5A, sizeof(pay));
	onrp_net_init(&p, src, false, net_test_eps, NET_TEST_EPS, NULL);
	for (int j = 0; j <= i; j++, off += taken) {
		size_t max = j == 0 ? 40U : sizeof(b);

		k = onrp_net_pdu_build(&p, BACKEND, ep, sn, 0, 0, pay, len, off, max, b, sizeof(b),
				       &taken);
		zassert_true(k > 0);
	}
	return join ? onrp_net_rx_join(to, src, b, (size_t)k, t, rx)
		    : onrp_net_rx(to, src, b, (size_t)k, t, rx);
}

static unsigned int held(bool join)
{
	unsigned int k = 0;

	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		k += sink.rx[i].used && sink.rx[i].join == join;
	}
	return k;
}

ZTEST(net_join, test_unfinished_messages)
{
	struct onrp_net_rx rx;

	/* One pledge, one message after the other: only its last is kept. */
	for (uint16_t sn = 0; sn < 20; sn++) {
		zassert_equal(part(&sink, 0x900, ONRP_CVG_EP_COJP, sn, 100, 0, true, sn, &rx),
			      -EINPROGRESS);
		zassert_equal(held(true), 1);
	}
	/* Many pledges: two buffers at most. */
	for (uint32_t i = 0; i < 20; i++) {
		zassert_equal(part(&sink, 0x900 + i, ONRP_CVG_EP_COJP, 1, 100, 0, true, 20, &rx),
			      -EINPROGRESS);
		zassert_true(held(true) <= 2);
	}
	/* A member's long message goes through while they are there ... */
	zassert_equal(part(&sink, PT_ID, ONRP_CVG_EP_ENVELOPE, 7, 250, 0, false, 21, &rx),
		      -EINPROGRESS);
	zassert_ok(part(&sink, PT_ID, ONRP_CVG_EP_ENVELOPE, 7, 250, 1, false, 22, &rx));
	zassert_equal(rx.len, 250);
	/* ... and so do as many at a time as there are buffers. */
	for (uint32_t i = 0; i < ONRP_NET_RX_BUFS; i++) {
		zassert_equal(part(&sink, 0x100 + i, ONRP_CVG_EP_ENVELOPE, 7, 100, 0, false, 23, &rx),
			      -EINPROGRESS, "member %u", i);
	}
	zassert_equal(held(true), 0, "the join's gave way");
	/* All buffers are the members': a pledge waits. */
	zassert_equal(part(&sink, 0x900, ONRP_CVG_EP_COJP, 99, 100, 0, true, 24, &rx), -ENOBUFS);
	for (uint32_t i = 0; i < ONRP_NET_RX_BUFS; i++) {
		zassert_ok(part(&sink, 0x100 + i, ONRP_CVG_EP_ENVELOPE, 7, 100, 1, false, 25, &rx));
	}
}

ZTEST(net_join, test_a_join_beside_it)
{
	struct onrp_net_rx rx;

	/* A device joins; a stranger begins message after message. */
	zassert_equal(part(&sink, 0x700, ONRP_CVG_EP_COJP, 3, 100, 0, true, 0, &rx), -EINPROGRESS);
	for (uint16_t sn = 0; sn < 20; sn++) {
		(void)part(&sink, 0x900, ONRP_CVG_EP_COJP, sn, 100, 0, true, 100U + sn, &rx);
	}
	zassert_ok(part(&sink, 0x700, ONRP_CVG_EP_COJP, 3, 100, 1, true, 1000, &rx));
	zassert_equal(rx.src, 0x700);
	/* What is not finished in ten seconds goes. */
	zassert_equal(held(true), 1);
	(void)part(&sink, PT_ID, ONRP_CVG_EP_ENVELOPE, 1, 100, 0, false, 11000, &rx);
	zassert_equal(held(true), 0);
	zassert_equal(held(false), 1);
}

ZTEST(net_join, test_a_members_flow_stays)
{
	struct onrp_net_flow *f = net_flow(&sink, PT_ID, ONRP_CVG_EP_COJP);
	struct onrp_net_rx rx;
	unsigned int joins = 0;

	/* The member's COJP message, complete, then strangers under its ID
	 * and under two hundred others. */
	zassert_ok(part(&sink, PT_ID, ONRP_CVG_EP_COJP, 9, 10, 0, false, 0, &rx));
	zassert_ok(part(&sink, PT_ID, ONRP_CVG_EP_COJP, 9, 10, 0, true, 1, &rx),
		   "a stranger's own flow, not a repeat of the member's");
	for (uint32_t i = 0; i < 200; i++) {
		zassert_ok(part(&sink, 0x1000 + i, ONRP_CVG_EP_COJP, 9, 10, 0, true, 2, &rx));
	}
	onrp_net_pledge_reset(&sink, PT_ID);
	zassert_true(f->used && f->peer == PT_ID && !f->join);
	zassert_equal(part(&sink, PT_ID, ONRP_CVG_EP_COJP, 9, 10, 0, false, 3, &rx), -EALREADY,
		      "still known as received");
	for (unsigned int i = 0; i < ONRP_NET_FLOW_MAX; i++) {
		joins += sink.flow[i].used && sink.flow[i].join;
	}
	zassert_true(joins <= 4U, "%u places for join links", joins);
}

ZTEST_SUITE(net_join, NULL, NULL, net_test_setup, NULL, NULL);
