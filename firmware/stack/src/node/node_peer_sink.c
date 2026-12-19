// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: a message from one node to another (rule D2,
 * <onrp/node_peer.h>), the sink's turn. Under the environment's lock.
 *
 *  - A member's message to another node comes as one to the backend. The
 *    sink sends it on as its own downlink (D1's path: by the route the
 *    destination registered, else flooded down the tree), from the
 *    sender, with the hops and the delay of the way up, with the QoS it
 *    came with.
 *  - Each turned message holds a place until its way down is done: its
 *    sent report is the sink's, never its app's. With QoS 1 the sender is
 *    then told (the result, QoS 1 too) and the place held until that is
 *    done; no buffer for the result now: again a second later.
 *  - No place free, a message to the sink itself, to the sender itself or
 *    to nobody: not taken, counted. A sender that waits hears nothing and
 *    gives up (node_peer.c).
 *  - A destination it has no path to (neither a child nor registered,
 *    D1), while other gateways are reached (onrp_sink_other_gateways_set(),
 *    node_peer_far.c): to its app, `to` set, with the way up's hops and
 *    delay; the gateway that has the destination sends it down. No place
 *    held: the word comes back through the app (onrp_sink_tell()).
 *  - To all (the broadcast address, QoS 0 only): the sink sends it to all
 *    as its own (M1, node_all.c), from the sender; its app hears nothing
 *    of it. Two such held at once already, the sink's own among them: not
 *    taken.
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg/ep.h>

#include "node_priv.h"

#define AGAIN_MS 1000U /* a result that found no buffer: tried again then (impl.) */

static int place(const struct onrp_node_peer *p)
{
	for (int i = 0; i < (int)ONRP_NODE_PEER_WAY; i++) {
		if (p->way[i].from == 0U) {
			return i;
		}
	}
	return -1;
}

/* The sender of place i told what became of its message. */
static void result(struct onrp_node *n, unsigned int i)
{
	struct onrp_node_peer *p = &n->peer;
	const uint8_t pdu[ONRP_NODE_PEER_RESULT_LEN] = {
		ONRP_NODE_PEER_RESULT, (uint8_t)(p->way[i].num >> 8), (uint8_t)p->way[i].num,
		p->way[i].ok ? 1U : 0U};
	int h = onrp_net_send(&n->net, n->ft, p->way[i].from, ONRP_CVG_EP_PEER_Q1, pdu, sizeof(pdu));

	if (h > 0) {
		p->way[i].handle = h;
	} else if (h != -ENOBUFS && h != -EAGAIN) {
		memset(&p->way[i], 0, sizeof(p->way[i])); /* it cannot be told */
	}
}

/* To a node under another gateway: to the app, for its host (D2). */
static bool away(struct onrp_node *n, const struct onrp_net_rx *rx, uint32_t to, uint32_t up_ms)
{
	const uint8_t *d = rx->data;
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_DATA};

	if (!n->peer.others || onrp_net_reaches(&n->net, n->ft, to)) {
		return false;
	}
	e.msg = (struct onrp_node_msg){
		.endpoint = node_peer_get16(&d[5]), .from = rx->src, .to = to,
		.num = node_peer_get16(&d[7]), .data = &d[ONRP_NODE_PEER_TO_HDR],
		.len = rx->len - ONRP_NODE_PEER_TO_HDR, .rssi_dbm = (int16_t)(rx->rssi_2 / 2),
		.snr_db = (int8_t)(rx->snr / 4), .tx_power_dbm = rx->tx_power_dbm,
		.delay_ms = up_ms == 0xFFFFFFFFU ? ONRP_NODE_DELAY_UNKNOWN : (int32_t)up_ms,
		.hops = rx->route.hop_count,
		.qos = rx->ep == ONRP_CVG_EP_PEER_Q1 ? ONRP_NODE_QOS_1 : ONRP_NODE_QOS_0};
	n->peer.away++;
	node_post(n, &e);
	return true;
}

/* To all, from the sender (M1). */
static void all(struct onrp_node *n, const struct onrp_net_rx *rx, uint32_t up_ms)
{
	const size_t len = rx->len - ONRP_NODE_PEER_TO_HDR;
	struct onrp_node_all_msg *m = NULL;

	if (rx->ep == ONRP_CVG_EP_PEER && len != 0U && len <= ONRP_NODE_ALL_MAX &&
	    !(n->all.msg[0].used && n->all.msg[1].used) &&
	    !(rx->has_delay && up_ms >= n->net.cfg.arq_life_ms)) {
		m = node_all_hold(n, node_peer_get16(&rx->data[5]), node_all_next(n), 1,
				  &rx->data[ONRP_NODE_PEER_TO_HDR], len);
	}
	if (m == NULL) {
		n->peer.refused++;
		return;
	}
	m->from = rx->src;
	m->up = rx->route.hop_count;
	n->peer.turned++;
	node_wake(n);
}

void node_peer_turn(struct onrp_node *n, const struct onrp_net_rx *rx)
{
	struct onrp_node_peer *p = &n->peer;
	const uint8_t *d = rx->data;
	const bool q1 = rx->ep == ONRP_CVG_EP_PEER_Q1;
	uint8_t hdr[ONRP_NODE_PEER_FROM_HDR];
	uint32_t to, up_ms;
	int i, h;

	if (rx->len < ONRP_NODE_PEER_TO_HDR || d[0] != ONRP_NODE_PEER_TO || n->ft == NULL) {
		p->refused++;
		return;
	}
	to = node_peer_get32(&d[1]);
	up_ms = rx->has_delay ? (rx->delay_us + 500U) / 1000U : 0xFFFFFFFFU;
	if (to == ONRP_NODE_BROADCAST) {
		all(n, rx, up_ms);
		return;
	}
	if (to == 0U || to >= ONRP_NODE_BACKEND || to == n->net.long_id || to == rx->src) {
		p->refused++;
		return;
	}
	if (!(rx->has_delay && up_ms >= n->net.cfg.arq_life_ms) && away(n, rx, to, up_ms)) {
		return;
	}
	i = place(p);
	if (i < 0) {
		p->refused++;
		return;
	}
	hdr[0] = ONRP_NODE_PEER_FROM;
	node_peer_put32(&hdr[1], rx->src);
	hdr[5] = d[5]; /* the app's endpoint, as it came */
	hdr[6] = d[6];
	hdr[7] = rx->route.hop_count;
	node_peer_put32(&hdr[8], up_ms);
	memset(&p->way[i], 0, sizeof(p->way[i]));
	p->way[i].from = rx->src;
	p->way[i].num = node_peer_get16(&d[7]);
	p->way[i].q1 = q1;
	/* Its life is the whole way's (D2): over on the way up, it goes no
	 * further; else the way down has what is left. */
	h = rx->has_delay && up_ms >= n->net.cfg.arq_life_ms
		    ? -ETIMEDOUT
		    : onrp_net_send_pre(&n->net, n->ft, to, rx->ep, hdr, sizeof(hdr),
					&d[ONRP_NODE_PEER_TO_HDR], rx->len - ONRP_NODE_PEER_TO_HDR);
	if (h > 0) {
		if (rx->has_delay) {
			onrp_net_life_left(&n->net, n->ft, h, n->net.cfg.arq_life_ms - up_ms);
		}
		p->way[i].handle = h;
		p->turned++;
		return;
	}
	p->refused++;
	if (q1) {
		p->way[i].word = true; /* not delivered: the sender hears it */
		result(n, (unsigned int)i);
	} else {
		p->way[i].from = 0U;
	}
}

int node_peer_word(struct onrp_node *n, uint32_t to, uint16_t num, bool delivered)
{
	struct onrp_node_peer *p = &n->peer;
	int i = place(p);

	if (i < 0) {
		return -ENOBUFS;
	}
	memset(&p->way[i], 0, sizeof(p->way[i]));
	p->way[i].from = to;
	p->way[i].num = num;
	p->way[i].q1 = true;
	p->way[i].word = true;
	p->way[i].ok = delivered;
	result(n, (unsigned int)i);
	if (p->way[i].from != 0U && p->way[i].handle == 0) {
		node_wake(n); /* no buffer: again in a second */
	}
	return 0;
}

bool node_peer_sink_sent(struct onrp_node *n, int handle, bool delivered)
{
	struct onrp_node_peer *p = &n->peer;

	for (unsigned int i = 0; i < ONRP_NODE_PEER_WAY; i++) {
		if (p->way[i].from == 0U || p->way[i].handle != handle) {
			continue;
		}
		if (p->way[i].word || !p->way[i].q1) {
			memset(&p->way[i], 0, sizeof(p->way[i])); /* all done */
			return true;
		}
		p->way[i].word = true;
		p->way[i].ok = delivered;
		p->way[i].handle = 0;
		result(n, i);
		if (p->way[i].from != 0U && p->way[i].handle == 0) {
			node_wake(n); /* no buffer: again in a second */
		}
		return true;
	}
	return false;
}

uint64_t node_peer_sink_poll(struct onrp_node *n)
{
	struct onrp_node_peer *p = &n->peer;
	bool again = false;

	for (unsigned int i = 0; n->ft != NULL && i < ONRP_NODE_PEER_WAY; i++) {
		if (p->way[i].from != 0U && p->way[i].word && p->way[i].handle == 0) {
			result(n, i);
			again |= p->way[i].from != 0U && p->way[i].handle == 0;
		}
	}
	return again ? node_ms(n) + AGAIN_MS : 0U;
}
