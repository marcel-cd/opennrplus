// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: one way in for every indication of its MAC instances
 * (doc/stack/node.org), in the radio's context with the
 * environment's lock held. What must happen now happens here; what is
 * the app's becomes an event for the node's thread (node_evt.c).
 *
 *  - Data and data results go to the data service; the app gets what is
 *    its own: a message for one of its endpoints (data, copied), the
 *    result of its send (sent); what passed through (forwarded).
 *  - A PT's association: what waited for a parent goes now (rule H1);
 *    link and parent. The CVG flow runs end to end, member to sink: a
 *    new parent is not a new CVG entity there, so the member keeps its
 *    flow and the SDUs it holds; a start draws a new random
 *    first sequence number (node.c).
 *  - The sink's FT: a child that associates with it directly starts its
 *    flow anew (TS 103 636-5 6.1: a new CVG entity); child. A router's FT
 *    keeps no flows of its children (it passes their SDUs on).
 *  - Source routing: the Route Register (-5 5.2.9.3, D1).
 *  - Route (rule E1): the parent's word, to the node's thread
 *    (before_route, then the FT).
 *  - The broadcast window: a message to all as data, broadcast
 *    set; the sink's own out into the window, to the sent hook.
 */

#include <string.h>

#include <onrp/cvg/ep.h>
#include <onrp/mac/msg.h>
#include <onrp/node.h>

#include "node_priv.h"

/* QoS 1 (rule Q1): what the data service's ARQ finished to the sent hook,
 * and its next wake-up from the MAC — after every indication and send. */
void node_arq(struct onrp_node *n)
{
	struct onrp_mac *m = n->pt != NULL ? n->pt : n->ft;
	struct onrp_net_tx done;
	uint64_t due;

	(void)m;
	if (m == NULL) {
		return;
	}
	while (onrp_net_arq_poll(&n->net, &done) == 1) {
		struct onrp_node_evt e = {.type = ONRP_NODE_EVT_SENT};

		e.sent.handle = (int)done.handle;
		e.sent.delivered = done.delivered;
		/* One node to node: confirmed up to the sink is not yet
		 * delivered, and the sink's own are its (node_peer.c). */
		if (!node_peer_sent(n, e.sent.handle, e.sent.delivered)) {
			node_post(n, &e);
		}
	}
	due = onrp_net_arq_due_us(&n->net);
	n->arq_due = due;
	node_wake(n); /* the earliest of QoS 1, CDD and the update (node_svc.c) */
}

/* The endpoint behind the number a message travelled under, and its QoS
 * (Q1, <onrp/cvg/ep.h>). */
static uint16_t app_ep(uint16_t wire, uint8_t *qos)
{
	const uint16_t ep = onrp_cvg_ep_of_q1(wire);

	*qos = ep != 0U ? ONRP_NODE_QOS_1 : ONRP_NODE_QOS_0;
	return ep != 0U ? ep : wire;
}

static void data(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_mac_data_rx *d)
{
	struct onrp_net_rx rx;
	int r = onrp_net_on_mac_data(&n->net, mac, d, &rx);
	struct onrp_node_evt e = {0};

	if (r == 0 && node_svc_data(n, mac, &rx)) {
		return; /* CDD's or the update's: the stack's own */
	}
	if (r == 0) {
		e.type = ONRP_NODE_EVT_DATA;
		/* The data service's buffer: the environment copies it if it
		 * queues the event (node_env.h). */
		e.msg = (struct onrp_node_msg){.from = rx.src, .data = rx.data, .len = rx.len,
					       .rssi_dbm = (int16_t)(rx.rssi_2 / 2),
					       .snr_db = (int8_t)(rx.snr / 4),
					       .tx_power_dbm = rx.tx_power_dbm,
					       .delay_ms = rx.has_delay
								   ? (int32_t)((rx.delay_us + 500U) / 1000U)
								   : ONRP_NODE_DELAY_UNKNOWN,
					       .hops = rx.route.hop_count,
					       .join = d->pledge,
					       .broadcast = rx.dst == ONRP_MAC_LONG_ID_BROADCAST};
		e.msg.endpoint = app_ep(rx.ep, &e.msg.qos);
		node_post(n, &e);
	} else if (r == ONRP_NET_FORWARDED) {
		e.type = ONRP_NODE_EVT_FORWARDED;
		e.fwd.from = d->peer_long_id;
		e.fwd.up = mac == n->ft;
		node_post(n, &e);
	}
}

static void sent(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_mac_data_tx *t)
{
	struct onrp_net_tx done;
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_SENT};

	if (onrp_net_on_mac_tx(&n->net, mac, t, &done) == 1) {
		e.sent.handle = (int)done.handle;
		e.sent.delivered = done.delivered;
		/* The CDD's content not delivered goes again (cdd.c). */
		onrp_cdd_sent(&n->cdd, (int)done.handle, done.delivered);
		/* A copy of a message to all: node_all.c tells; one node to
		 * node: node_peer.c. */
		if (!node_all_sent(n, (int)done.handle, done.delivered) &&
		    !node_peer_sent(n, (int)done.handle, done.delivered)) {
			node_post(n, &e);
		}
	}
}

/* A message to all went out into the window, or was dropped. */
static void win_sent(struct onrp_node *n, const struct onrp_mac_win_tx *t)
{
	struct onrp_net_tx done;
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_SENT};

	if (onrp_net_on_mac_win_tx(&n->net, t, &done) == 1) {
		e.sent.handle = (int)done.handle;
		e.sent.delivered = done.delivered;
		node_post(n, &e);
	}
}

static void pt_assoc(struct onrp_node *n, const struct onrp_mac_assoc_ind *a)
{
	struct onrp_mac *pt = n->pt;
	struct onrp_mac_status st;
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_PARENT, .join = n->pledge};

	if (a->event == ONRP_MAC_ASSOC_UNANSWERED && !n->pledge) {
		/* Its keys may have missed a key change: the join service
		 * decides (K2). */
		const struct onrp_node_evt u = {
			.type = ONRP_NODE_EVT_UNANSWERED,
			.unanswered = n->unanswered < UINT8_MAX ? ++n->unanswered : UINT8_MAX,
		};

		node_post(n, &u);
	}
	if (a->event != ONRP_MAC_ASSOC_ACCEPTED) {
		if (n->linked) {
			n->linked = false;
			node_link(n, ONRP_NODE_LINK_LOST);
		}
		return;
	}
	if (!n->pledge) {
		n->unanswered = 0;
	}
	onrp_net_on_mac_assoc(&n->net, pt); /* what waited for a parent (H1) */
	n->linked = true;
	node_link(n, ONRP_NODE_LINK_UP);
	e.parent = (struct onrp_node_parent){
		.long_id = a->peer_long_id,
		.network_id = onrp_phy_network_id(pt->env->phy),
		.rssi_dbm = (int16_t)(a->rssi_2 / 2),
		.cost = 255,
	};
	if (onrp_mac_status_get(pt, &st) == 0) {
		e.parent.channel = st.carrier;
		e.parent.cost = st.route_cost >= ONRP_MAC_ROUTE_COST_NONE ? 255 : (uint8_t)st.route_cost;
	}
	node_post(n, &e);
}

static void ft_assoc(struct onrp_node *n, const struct onrp_mac_assoc_ind *a)
{
	bool came = a->event == ONRP_MAC_ASSOC_ACCEPTED;
	const struct onrp_node_evt e = {
		.type = ONRP_NODE_EVT_CHILD,
		.child = {
			.long_id = a->peer_long_id,
			.event = came ? ONRP_NODE_CHILD_CAME : ONRP_NODE_CHILD_WENT,
			.routes = came && onrp_mac_child_routes(n->ft, a->peer_long_id),
			.join = a->pledge,
		},
	};

	if (a->event == ONRP_MAC_ASSOC_REJECTED) {
		return; /* a request it turned away: no child came or went */
	}
	if (came && a->pledge) {
		/* Its Long RD ID is a claim: the member with that ID, should
		 * there be one, keeps its flows. */
		onrp_net_pledge_reset(&n->net, a->peer_long_id);
	} else if (came && n->cfg.role == ONRP_NODE_ROLE_SINK) {
		/* -5 6.1, 6.2.5: a child that kept its flows (a lost link, a
		 * move) sends again what its link did not see confirmed; the
		 * sink keeps its numbers, so a copy it had already goes. */
		bool kept = a->setup_cause != ONRP_MAC_SETUP_INITIAL &&
			    a->setup_cause != ONRP_MAC_SETUP_NEW_FLOWS;

		onrp_net_peer_reset(&n->net, a->peer_long_id, kept);
	}
	node_post(n, &e);
}

/* The event hook: the indication without the octets it pointed to. */
static void mac_event(struct onrp_node *n, const struct onrp_mac_ind *ind)
{
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_MAC, .mac = *ind};

	if (ind->type == ONRP_MAC_IND_RX_PDU) {
		e.mac.rx.pdu = NULL;
	} else if (ind->type == ONRP_MAC_IND_DATA) {
		e.mac.data.sdu = NULL;
	}
	node_post(n, &e);
}

void onrp_node_mac_ind(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_mac_ind *ind)
{
	if (n == NULL || mac == NULL || ind == NULL) {
		return;
	}
	if (n->cfg.hooks != NULL && n->cfg.hooks->event != NULL) {
		mac_event(n, ind);
	}
	node_svc_ind(n, mac, ind); /* CDD and the update hear beacons, links */
	switch (ind->type) {
	case ONRP_MAC_IND_DATA:
		data(n, mac, &ind->data);
		break;
	case ONRP_MAC_IND_DATA_TX:
		sent(n, mac, &ind->data_tx);
		break;
	case ONRP_MAC_IND_SOURCE_ROUTING:
		onrp_net_on_mac_sr(&n->net, mac, &ind->sr);
		break;
	case ONRP_MAC_IND_WIN_TX:
		win_sent(n, &ind->win_tx);
		break;
	case ONRP_MAC_IND_ASSOC:
		if (mac == n->pt) {
			pt_assoc(n, &ind->assoc);
		} else {
			ft_assoc(n, &ind->assoc);
		}
		break;
	case ONRP_MAC_IND_ROUTE: {
		const struct onrp_node_evt e = {.type = ONRP_NODE_EVT_ROUTE,
						.route = ind->route.route};

		node_post(n, &e);
		break;
	}
	default:
		break;
	}
	node_arq(n);
}
