// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: one way in for every indication of its MAC instances (plan
 * 4.5n, doc/stack/node.org) — what an app copied before.
 *
 *  - Data and data results go to the data service; the app gets what is
 *    its own: a message for one of its endpoints (data), the result of
 *    its send (sent); what passed through (forwarded) is shown.
 *  - A PT's association: what waited for a parent goes now (rule H1);
 *    link and parent. The CVG flow runs end to end, member to sink: a
 *    new parent is not a new CVG entity there, so the member keeps its
 *    flow and the SDUs it holds (4.5c-2); a start draws a new random
 *    first sequence number (node.c).
 *  - The sink's FT: a child that associates with it directly starts its
 *    flow anew (TS 103 636-5 6.1: a new CVG entity); child. A router's FT
 *    keeps no flows of its children (it passes their SDUs on).
 *  - Source routing: the Route Register (-5 5.2.9.3, D1).
 *  - Route (rule E1): the FT starts on the parent's word — unless
 *    before_route declines — and stops when it ends; role.
 */

#include <errno.h>

#include <onrp/node.h>

#include "node_priv.h"

void node_link(struct onrp_node *n, enum onrp_node_link state)
{
	const struct onrp_node_hooks *h = n->cfg.hooks;

	if (h != NULL && h->link != NULL) {
		h->link(n->cfg.user, state);
	}
}

static void data(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_mac_data_rx *d)
{
	const struct onrp_node_hooks *h = n->cfg.hooks;
	struct onrp_net_rx rx;
	int r = onrp_net_on_mac_data(&n->net, mac, d, &rx);

	if (h == NULL) {
		return;
	}
	if (r == 0 && h->data != NULL) {
		const struct onrp_node_msg m = {.ep = rx.ep, .from = rx.src, .data = rx.data,
						.len = rx.len, .rssi_dbm = (int16_t)(rx.rssi_2 / 2),
						.hops = rx.route.hop_count};

		h->data(n->cfg.user, &m);
	} else if (r == ONRP_NET_FORWARDED && h->forwarded != NULL) {
		h->forwarded(n->cfg.user, d->peer_long_id, mac == &n->ft);
	}
}

static void pt_assoc(struct onrp_node *n, const struct onrp_mac_assoc_ind *a)
{
	const struct onrp_node_hooks *h = n->cfg.hooks;
	struct onrp_mac *pt = &n->pt;

	if (a->event != ONRP_MAC_ASSOC_ACCEPTED) {
		if (n->linked) {
			n->linked = false;
			node_link(n, ONRP_NODE_LINK_LOST);
		}
		return;
	}
	onrp_net_on_mac_assoc(&n->net, pt); /* what waited for a parent (H1) */
	n->linked = true;
	node_link(n, ONRP_NODE_LINK_UP);
	if (h != NULL && h->parent != NULL) {
		struct onrp_mac_status st;
		struct onrp_node_ft p = {
			.long_id = a->peer_long_id,
			.network_id = onrp_phy_network_id(pt->env->phy),
			.rssi_dbm = (int16_t)(a->rssi_2 / 2),
			.cost = 255,
		};

		if (onrp_mac_status_get(pt, &st) == 0) {
			p.channel = st.carrier;
			p.cost = st.route_cost >= ONRP_MAC_ROUTE_COST_NONE ? 255 : (uint8_t)st.route_cost;
		}
		h->parent(n->cfg.user, &p);
	}
}

static void ft_assoc(struct onrp_node *n, const struct onrp_mac_assoc_ind *a)
{
	const struct onrp_node_hooks *h = n->cfg.hooks;
	bool came = a->event == ONRP_MAC_ASSOC_ACCEPTED;

	if (came && n->cfg.role == ONRP_NODE_SINK) {
		onrp_net_peer_reset(&n->net, a->peer_long_id); /* 6.1 */
	}
	if (h != NULL && h->child != NULL) {
		const struct onrp_node_child c = {
			.long_id = a->peer_long_id,
			.event = came ? ONRP_NODE_CHILD_CAME : ONRP_NODE_CHILD_WENT,
			.routes = came && onrp_mac_child_routes(&n->ft, a->peer_long_id),
		};

		h->child(n->cfg.user, &c);
	}
}

static void route(struct onrp_node *n, bool on)
{
	const struct onrp_node_hooks *h = n->cfg.hooks;

	if (!n->cfg.may_route || on == n->ft.running) {
		return;
	}
	if (on && h != NULL && h->before_route != NULL &&
	    h->before_route(n->cfg.user) != ONRP_NODE_GO) {
		return; /* declined: the appointment lapses (E1) */
	}
	if ((on ? onrp_mac_start(&n->ft) : onrp_mac_stop(&n->ft)) != 0) {
		return;
	}
	if (h != NULL && h->role != NULL) {
		h->role(n->cfg.user, on);
	}
}

void onrp_node_mac_ind(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_mac_ind *ind)
{
	const struct onrp_node_hooks *h;
	struct onrp_net_tx t;

	if (n == NULL || mac == NULL || ind == NULL) {
		return;
	}
	h = n->cfg.hooks;
	if (h != NULL && h->event != NULL) {
		h->event(n->cfg.user, ind);
	}
	switch (ind->type) {
	case ONRP_MAC_IND_DATA:
		data(n, mac, &ind->data);
		break;
	case ONRP_MAC_IND_DATA_TX:
		if (onrp_net_on_mac_tx(&n->net, mac, &ind->data_tx, &t) == 1 && h != NULL &&
		    h->sent != NULL) {
			h->sent(n->cfg.user, (int)t.handle, t.delivered);
		}
		break;
	case ONRP_MAC_IND_SOURCE_ROUTING:
		onrp_net_on_mac_sr(&n->net, mac, &ind->sr);
		break;
	case ONRP_MAC_IND_ASSOC:
		if (mac == &n->pt) {
			pt_assoc(n, &ind->assoc);
		} else {
			ft_assoc(n, &ind->assoc);
		}
		break;
	case ONRP_MAC_IND_ROUTE:
		route(n, ind->route.route);
		break;
	default:
		break;
	}
}
