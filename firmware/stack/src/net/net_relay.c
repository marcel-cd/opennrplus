// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The data service: a router's join relay (plan 4.5d-2, rules J1, J2) —
 * RFC 9031's Join Proxy, stateless (<onrp/cvg/relay.h>).
 *
 *  - Up: a pledge child's join message (the CoJP endpoint, over its join
 *    link, to the backend) is not passed on as it is — over the router's
 *    secured link it would look authenticated — but wrapped with the
 *    pledge's name, taken from the MAC peer, and sent as the router's own
 *    on the relay endpoint.
 *  - Down: a relay message for the router names one of its pledges; the
 *    answer goes to that pledge over its join link on the CoJP endpoint,
 *    as from the backend. Not its pledge, or not a pledge: dropped.
 * A relayed message is at most ONRP_NET_SDU_SHORT - 8 octets (the join's
 * are 63 to 156 on the bench, 4.5n); a longer one is dropped and counted.
 */

#include <errno.h>

#include <onrp/cvg/ep.h>
#include <onrp/cvg/relay.h>
#include <onrp/id.h>
#include <onrp/mac/core.h>
#include <onrp/net.h>

#include "net_priv.h"

int net_relay_up(struct onrp_net *n, struct onrp_mac *mac, const struct onrp_mac_data_rx *d,
		 uint32_t now_ms)
{
	uint8_t buf[ONRP_NET_SDU_SHORT]; /* a join message is short (plan 4.8) */
	uint8_t eui[ONRP_ID_EUI64_LEN];
	struct onrp_net_rx rx = {.peer = d->peer_long_id};
	int k, h;

	if (n->sink || n->down == NULL || mac != n->down || !d->pledge) {
		return -ENOENT;
	}
	k = net_rx(n, d->peer_long_id, d->sdu, d->len, now_ms, NET_RX_JOIN | NET_RX_RELAY, &rx);
	if (k != 0) {
		return k; /* a segment taken, a duplicate, not the join's */
	}
	onrp_id_pseudo_eui(d->peer_long_id, eui);
	k = onrp_relay_encode(eui, rx.data, rx.len, buf, sizeof(buf));
	h = k < 0 ? k : onrp_net_send(n, n->up, NET_LONG_ID_BACKEND, ONRP_CVG_EP_COJP_RELAY, buf,
				      (size_t)k);
	if (h < 0) {
		n->stats.relay_drop++;
		return h;
	}
	n->stats.relay_up++;
	return ONRP_NET_FORWARDED;
}

int net_relay_down(struct onrp_net *n, const struct onrp_net_rx *rx)
{
	uint8_t eui[ONRP_ID_EUI64_LEN];
	const uint8_t *msg;
	size_t len;
	uint32_t id;
	int h;

	if (n->sink || n->down == NULL || rx->ep != ONRP_CVG_EP_COJP_RELAY) {
		return -ENOENT;
	}
	if (onrp_relay_decode(rx->data, rx->len, eui, &msg, &len) != 0 ||
	    !onrp_id_pseudo_long_id(eui, &id) || !onrp_mac_link_pledge(n->down, id)) {
		n->stats.relay_drop++;
		return -EPERM; /* only to its own pledges (J1) */
	}
	h = onrp_net_send(n, n->down, id, ONRP_CVG_EP_COJP, msg, len);
	if (h < 0) {
		n->stats.relay_drop++;
		return h;
	}
	n->stats.relay_down++;
	return ONRP_NET_FORWARDED;
}
