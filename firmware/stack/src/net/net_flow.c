// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG flows of the data service (<onrp/net.h>): the 12-bit sequence
 * number of the CVG SDUs (TS 103 636-5 6.2.7: "one higher than the
 * previous using the same CVG flow") and the Duplicate Removal procedure
 * (6.2.5) for complete SDUs — a segment's offset is checked by the
 * reassembly (net_seg.c). A flow is the far end (routing source /
 * destination) and the endpoint.
 *
 * "Already received within the current cycle of the sequence number" is
 * read as (impl.): within the last NET_DUP_WINDOW numbers below the
 * highest one received. Ahead by less than half the cycle (2048): new,
 * the window moves. Further behind than the window: the sender started
 * again (a reboot with a new random first number), taken and the window
 * restarts there — a duplicate that late is not caught. Single hop, a
 * duplicate is a PDU sent again after a lost HARQ ACK (by the MAC, or
 * by the DLC, 5.2.6): the next occurrence, one number back.
 */

#include <string.h>

#include "net_priv.h"

#define NET_DUP_WINDOW 32U   /* bits of rx_seen */
#define SN_HALF        2048U /* half the 12-bit cycle */

struct onrp_net_flow *net_flow(struct onrp_net *n, uint32_t peer, uint16_t ep)
{
	struct onrp_net_flow *lru = &n->flow[0];

	n->clock++;
	for (unsigned int i = 0; i < ONRP_NET_FLOW_MAX; i++) {
		struct onrp_net_flow *f = &n->flow[i];

		if (f->used && f->peer == peer && f->ep == ep) {
			f->used_at = n->clock;
			return f;
		}
		/* The first free slot, else the oldest. */
		if (lru->used && (!f->used || f->used_at < lru->used_at)) {
			lru = f;
		}
	}
	*lru = (struct onrp_net_flow){
		.used = true, .peer = peer, .ep = ep, .used_at = n->clock,
		.tx_sn = (uint16_t)(n->sn_seed & ONRP_CVG_SN_MASK),
	};
	return lru;
}

bool net_flow_rx_dup(struct onrp_net_flow *f, uint16_t sn)
{
	uint16_t ahead = (uint16_t)((sn - f->rx_top) & ONRP_CVG_SN_MASK);
	uint16_t back = (uint16_t)((f->rx_top - sn) & ONRP_CVG_SN_MASK);

	if (!f->rx_valid || (ahead >= SN_HALF && back >= NET_DUP_WINDOW)) {
		f->rx_valid = true;
		f->rx_top = sn;
		f->rx_seen = 1;
		return false;
	}
	if (ahead != 0 && ahead < SN_HALF) {
		f->rx_seen = ahead >= NET_DUP_WINDOW ? 0 : f->rx_seen << ahead;
		f->rx_seen |= 1;
		f->rx_top = sn;
		return false;
	}
	if (f->rx_seen & (1UL << back)) {
		return true;
	}
	f->rx_seen |= 1UL << back;
	return false;
}

bool net_flow_rx_seen(const struct onrp_net_flow *f, uint16_t sn)
{
	uint16_t back = (uint16_t)((f->rx_top - sn) & ONRP_CVG_SN_MASK);

	return f->rx_valid && back < NET_DUP_WINDOW && (f->rx_seen & (1UL << back)) != 0;
}

void onrp_net_sn_seed(struct onrp_net *n, uint32_t seed)
{
	n->sn_seed = (uint16_t)(seed & ONRP_CVG_SN_MASK);
}

void onrp_net_peer_reset(struct onrp_net *n, uint32_t peer, bool kept)
{
	/* A PT has one link, and its flows are with the backend: all of it. */
	bool all = !n->sink;

	for (unsigned int i = 0; i < ONRP_NET_FLOW_MAX; i++) {
		struct onrp_net_flow *f = &n->flow[i];

		if (f->used && (all || f->peer == peer) && !kept) {
			/* What it sent us is forgotten (it started again); ours
			 * count on (6.2.7): one that kept its flow would take them
			 * for duplicates if they started where they once did. */
			f->rx_valid = false;
			f->rx_top = 0;
			f->rx_seen = 0;
		}
	}
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		if (n->tx[i].used && (all || n->tx[i].peer == peer)) {
			n->tx[i].used = false; /* the MAC drops its queue too (5.8.6) */
		}
	}
	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		if (n->rx[i].used && (all || n->rx[i].src == peer)) {
			n->rx[i].used = false;
		}
	}
}
