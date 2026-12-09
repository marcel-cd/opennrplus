// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: one complete SDU built in place (<onrp/net.h>),
 * for the update's transfer TBs (plan 7.1c, doc/stack/update.org). Hop by
 * hop to a neighbour (routing type 101, 5.2.8.4.1): the caller writes the
 * payload after the headers' room, the headers go in front — DLC service
 * type 2 as every PDU (W1, 5.2.3.1) with the next DLC sequence number,
 * one Data EP IE with a 16-bit length and the flow's next CVG sequence
 * number (6.2.7, Duplicate Removal at the far end). No TX buffer between
 * it and the MAC; a PDU the MAC gives up is not sent again here (impl.:
 * the update asks for its block again).
 */

#include <errno.h>

#include <onrp/net.h>

#include "net_priv.h"

size_t onrp_net_one_head(const struct onrp_net *n, uint32_t dst, uint16_t ep)
{
	struct onrp_dlc_route r;

	if (n == NULL || !net_ep_tx(n, ep) || net_route_for(n, dst, ep, &r) != 0 ||
	    r.type != ONRP_DLC_ROUTE_LOCAL_FLOOD) {
		return 0; /* hop by hop only */
	}
	/* The Data EP IE's length takes 16 bits above 255 octets (6.3.5). */
	return ONRP_DLC_HDR1_LEN + (size_t)onrp_dlc_route_len(&r) + ONRP_CVG_DATA_EP_OVERHEAD + 1U;
}

int onrp_net_one_finish(struct onrp_net *n, uint32_t dst, uint16_t ep, uint8_t *buf, size_t cap,
			size_t len)
{
	size_t h = onrp_net_one_head(n, dst, ep), taken = 0;
	struct onrp_net_flow *f;
	int k;

	if (h == 0U || buf == NULL || len == 0U || h + len > cap) {
		return -EINVAL;
	}
	f = net_flow(n, dst, ep);
	/* The payload is in place: the IE's memmove leaves it there (or moves
	 * it one octet down, an 8-bit length). */
	k = onrp_net_pdu_build(n, dst, ep, f->tx_sn, n->dlc_sn, 0U, &buf[h], len, 0U, cap, buf, cap,
			       &taken);
	if (k < 0 || taken != len) {
		return k < 0 ? k : -EMSGSIZE;
	}
	f->tx_sn = (uint16_t)((f->tx_sn + 1U) & ONRP_CVG_SN_MASK);
	n->dlc_sn = (uint16_t)((n->dlc_sn + 1U) & ONRP_DLC_SN_MASK);
	n->stats.pdu_out++;
	n->stats.out++;
	return k;
}
