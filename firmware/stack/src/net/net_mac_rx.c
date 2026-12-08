// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service on the MAC core, receiving: an ONRP_MAC_IND_DATA
 * through the router's forwarding (net_fwd.c, net_down.c), the join relay
 * (net_relay.c), the sink's routes (net_route.c), then the CVG (net.c);
 * the ARQ Feedback a QoS 1 SDU is owed goes back over the MAC it came
 * through (net_arq_mac.c). Split from net_mac.c (plan 4.5f).
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>

#include "net_priv.h"

int onrp_net_on_mac_data(struct onrp_net *n, struct onrp_mac *mac,
			 const struct onrp_mac_data_rx *d, struct onrp_net_rx *out)
{
	uint64_t now = net_now_us(mac);
	uint8_t flags = d->pledge ? NET_RX_JOIN : 0U;
	int err;

	if (d->broadcast) {
		return net_bcast_rx(n, d, out); /* the parent's window (7.1b) */
	}
	*out = (struct onrp_net_rx){.peer = d->peer_long_id, .rssi_2 = d->rssi_2};
	/* A router (4.5): a child's uplink goes on to the parent; a downlink
	 * not its own on to a child (4.5d). The sink: a Route Register or a
	 * Route Error (4.5d). */
	if (!n->sink && n->down != NULL && mac == n->down && !d->pledge) {
		err = net_fwd_rx(n, d->sdu, d->len, now);
		if (err != -ENOENT) {
			return err;
		}
	}
	/* A router's pledge: its join message, relayed (4.5d-2). */
	err = net_relay_up(n, mac, d, (uint32_t)(now / 1000U));
	if (err != -ENOENT) {
		return err;
	}
	if (!n->sink && n->down != NULL && mac == n->up) {
		err = net_down_rx(n, d->sdu, d->len, now);
		if (err != -ENOENT) {
			return err;
		}
	}
	if (n->sink && !d->pledge && net_route_rx(n, mac, d->sdu, d->len) == 0) {
		return ONRP_NET_FORWARDED; /* taken; nothing for the application */
	}
	/* The sink: a router's child sends others' uplinks. */
	if (n->sink && !d->pledge && onrp_mac_child_routes(mac, d->peer_long_id)) {
		flags |= NET_RX_ROUTER;
	}
	err = net_rx(n, d->peer_long_id, d->sdu, d->len, (uint32_t)(now / 1000U), flags, out);
	out->rssi_2 = d->rssi_2;
	net_arq_flush(n, mac); /* QoS 1: the feedback it is owed (net_arq.c) */
	if (err == 0) {
		int r = net_relay_down(n, out); /* an answer for one of its pledges */

		if (r != -ENOENT) {
			return r;
		}
	}
	return err;
}

size_t onrp_net_send_one_max(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst,
			     uint16_t ep)
{
	/* The link's MAC SDU: a child's link length decides it (plan 4.6). */
	return onrp_net_one_pdu_max(n, dst, ep, onrp_mac_data_max_to(mac, dst));
}
