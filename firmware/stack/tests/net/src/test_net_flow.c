// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG flows of the data service (net_flow.c): Duplicate Removal (TS 103
 * 636-5 6.2.5) on the 12-bit sequence numbers of complete SDUs (6.2.7)
 * per source and endpoint, with the window read of "the current cycle"
 * (doc/stack/dlc.org); the first number from the seed; a new association
 * forgets the flow; the least recently used flow gives way.
 */

#include <errno.h>

#include <zephyr/ztest.h>

#include "net_priv.h"
#include "net_test.h"

/* One "x" from `src` to the backend with sequence number sn, at the sink. */
static int rx_at_sink(uint32_t src, uint16_t sn)
{
	struct onrp_net p;
	struct onrp_net_rx rx;
	uint8_t b[32];
	int n;

	onrp_net_init(&p, src, false, net_test_eps, NET_TEST_EPS, NULL);
	n = net_test_pdu(&p, BACKEND, ONRP_CVG_EP_ENVELOPE, sn, "x", 1, b, sizeof(b));
	zassert_true(n > 0);
	return onrp_net_rx(&sink, src, b, (size_t)n, 0, &rx);
}

ZTEST(net_flow, test_duplicates)
{
	zassert_ok(rx_at_sink(PT_ID, 0));
	zassert_equal(rx_at_sink(PT_ID, 0), -EALREADY, "the same SDU again");
	zassert_ok(rx_at_sink(PT_ID, 1));
	zassert_ok(rx_at_sink(PT_ID, 2));
	zassert_equal(rx_at_sink(PT_ID, 1), -EALREADY);
	/* Out of order within the window: taken once. */
	zassert_ok(rx_at_sink(PT_ID, 5));
	zassert_ok(rx_at_sink(PT_ID, 4));
	zassert_equal(rx_at_sink(PT_ID, 4), -EALREADY);
	zassert_equal(sink.stats.dup, 3);
	zassert_equal(sink.stats.in, 5);
}

ZTEST(net_flow, test_cycle)
{
	/* Across the 12-bit wrap. */
	zassert_ok(rx_at_sink(PT_ID, 4094));
	zassert_ok(rx_at_sink(PT_ID, 4095));
	zassert_ok(rx_at_sink(PT_ID, 0));
	zassert_equal(rx_at_sink(PT_ID, 4095), -EALREADY);
	/* A jump ahead (< half the cycle) is new; 32 back is out of the
	 * window: the sender started again, taken (impl.). */
	zassert_ok(rx_at_sink(PT_ID, 100));
	zassert_ok(rx_at_sink(PT_ID, 69), "31 back: in the window, not seen");
	zassert_equal(rx_at_sink(PT_ID, 69), -EALREADY);
	zassert_ok(rx_at_sink(PT_ID, 68), "32 back: outside the window");
	zassert_ok(rx_at_sink(PT_ID, 70));
	zassert_equal(rx_at_sink(PT_ID, 68), -EALREADY, "the window restarted at 68");
}

ZTEST(net_flow, test_per_source_and_endpoint)
{
	struct onrp_net_rx rx;
	uint8_t b[32];
	int n;

	/* Two sources, the same number: two flows. */
	zassert_ok(rx_at_sink(PT_ID, 7));
	zassert_ok(rx_at_sink(PT_ID + 1, 7));
	/* Another endpoint, the same number: a flow of its own, with
	 * duplicate removal like every endpoint. */
	n = net_test_pdu(&pt, BACKEND, ONRP_CVG_EP_COJP, 7, "j", 1, b, sizeof(b));
	zassert_ok(onrp_net_rx(&sink, PT_ID, b, (size_t)n, 0, &rx));
	zassert_equal(onrp_net_rx(&sink, PT_ID, b, (size_t)n, 0, &rx), -EALREADY);
	zassert_equal(sink.stats.dup, 1);
	/* An association anew after a lost link: the child kept its flows and
	 * sends again what was not confirmed; a copy the sink had goes. */
	onrp_net_peer_reset(&sink, PT_ID, true);
	zassert_equal(rx_at_sink(PT_ID, 7), -EALREADY, "a repeat after a lost link");
	zassert_ok(rx_at_sink(PT_ID, 8));
	/* An initial association: a new CVG entity, the number may start anew. */
	onrp_net_peer_reset(&sink, PT_ID, false);
	zassert_ok(rx_at_sink(PT_ID, 7));
	zassert_equal(rx_at_sink(PT_ID + 1, 7), -EALREADY, "the other flow kept");
}

ZTEST(net_flow, test_tx_seed_and_eviction)
{
	struct onrp_net_flow *f;

	onrp_net_sn_seed(&pt, 0x12345);
	f = net_flow(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE);
	zassert_equal(f->tx_sn, 0x345, "12 bits of the seed");
	zassert_equal(net_flow(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE), f, "found again");
	/* Full: the least recently used flow gives way. */
	for (uint32_t i = 1; i <= ONRP_NET_FLOW_MAX; i++) {
		(void)net_flow(&sink, i, ONRP_CVG_EP_ENVELOPE);
	}
	(void)net_flow(&sink, 1, ONRP_CVG_EP_ENVELOPE); /* used again: 2 is the oldest */
	(void)net_flow(&sink, 1000, ONRP_CVG_EP_ENVELOPE);
	for (unsigned int i = 0; i < ONRP_NET_FLOW_MAX; i++) {
		zassert_false(sink.flow[i].used && sink.flow[i].peer == 2, "2 gave way");
	}
	zassert_true(sink.flow[0].used && sink.flow[0].peer == 1, "1 stayed");
}

/* More far ends than the table holds, each sent to in turn: a flow that
 * gave way and comes again repeats no number, so none of its messages is
 * taken for a repeat. */
ZTEST(net_flow, test_more_nodes_than_places)
{
	const uint32_t nodes = ONRP_NET_FLOW_MAX + 10U;
	static uint16_t last[ONRP_NET_FLOW_MAX + 10U];

	for (int round = 0; round < 50; round++) {
		for (uint32_t i = 0; i < nodes; i++) {
			struct onrp_net_flow *f = net_flow(&sink, 0x100 + i, ONRP_CVG_EP_ENVELOPE);
			uint16_t ahead = (uint16_t)((f->tx_sn - last[i]) & ONRP_CVG_SN_MASK);

			if (round > 0) {
				zassert_true(ahead != 0 && ahead < 2048, "node %u, round %d: %u ahead",
					     i, round, ahead);
			}
			last[i] = f->tx_sn;
			net_flow_sent(&sink, f);
		}
	}
}

/* Its window is forgotten once no repeat can come any more. */
ZTEST(net_flow, test_started_again_long_after)
{
	const uint32_t late = 2U * sink.cfg.arq_life_ms + 2000U;
	struct onrp_net_rx rx;
	uint8_t b[32];
	int n = net_test_pdu(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 5, "x", 1, b, sizeof(b));

	zassert_ok(onrp_net_rx(&sink, PT_ID, b, (size_t)n, 0, &rx));
	zassert_equal(onrp_net_rx(&sink, PT_ID, b, (size_t)n, sink.cfg.arq_life_ms, &rx), -EALREADY);
	zassert_ok(onrp_net_rx(&sink, PT_ID, b, (size_t)n, sink.cfg.arq_life_ms + late, &rx),
		   "a new message that happens to have the number");
}

ZTEST_SUITE(net_flow, NULL, NULL, net_test_setup, NULL, NULL);
