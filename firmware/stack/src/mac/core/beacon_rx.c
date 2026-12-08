// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: received MAC PDUs through the codec — the header for every
 * PDU, and for a beacon of our network (TS 103 636-4 5.8.2) the message
 * and the IEs the PT acts on: Random Access Resource, Route Info,
 * Access Token, RD capability short, Joining Information. A beacon is
 * ours if its Beacon header carries the 24 MSB of our Network ID
 * (4.2.3.1; the PHY already filtered the 8 LSB) — or any, while a
 * pledge searches every network (5.2c). Secured PDUs need the keys
 * (4.2e): S1 beacons are plain text.
 */

#include <string.h>

#include <onrp/mac.h>

#include "core_priv.h"

static void take(struct mac_beacon *b, const struct onrp_mac_ie_val *v)
{
	switch (v->type) {
	case ONRP_MAC_IE_NETWORK_BEACON:
		if (b->kind == 0) {
			b->kind = ONRP_MAC_BEACON_NETWORK;
			b->nb = v->nb;
		}
		break;
	case ONRP_MAC_IE_CLUSTER_BEACON:
		if (b->kind == 0) {
			b->kind = ONRP_MAC_BEACON_CLUSTER;
			b->cb = v->cb;
		}
		break;
	case ONRP_MAC_IE_RACH:
		b->has_rach = true;
		b->rach = v->rach;
		break;
	case ONRP_MAC_IE_ROUTE_INFO:
		b->has_route = true;
		b->route = v->route_info;
		break;
	case ONRP_MAC_IE_SOURCE_ROUTING:
		b->has_sr = true;
		b->sr = v->sr;
		break;
	case ONRP_MAC_IE_ACCESS_TOKEN:
		b->has_token = true;
		b->nonce = v->access_token.nonce;
		break;
	case ONRP_MAC_IE_RD_CAP_SHORT:
		b->has_cap = true;
		b->cap = v->rd_cap_short;
		break;
	case ONRP_MAC_IE_JOINING_INFO:
		b->joining = mac_joining_cojp(&v->joining_info);
		break;
	default:
		break; /* not needed to follow a beacon */
	}
}

int mac_rx_decode(const uint8_t *pdu, size_t len, uint32_t network_id, bool any,
		  struct onrp_mac_hdr *hdr, struct mac_beacon *b)
{
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_ie_val v;
	int err;

	memset(b, 0, sizeof(*b));
	memset(hdr, 0, sizeof(*hdr));
	err = onrp_mac_pdu_parse(pdu, len, hdr, &it);
	if (err < 0) {
		return err;
	}
	if (hdr->type != ONRP_MAC_HDR_BEACON || hdr->sec != ONRP_MAC_SEC_NONE ||
	    (!any && hdr->nid_msb24 != (network_id >> 8))) {
		return 0;
	}
	while (onrp_mac_ie_next(&it, &ie) > 0) {
		/* cl. 6.4.1: an IE with a reserved code is incorrect and not
		 * acted on; the IEs before and after it still count. */
		if (onrp_mac_ie_parse(&ie, &v) == 0) {
			take(b, &v);
		}
	}
	/* cl. 6.4.2.3: a Cluster Beacon is always followed by the RACH IE;
	 * without it the beacon is not usable (impl.: ignored). */
	if (b->kind == ONRP_MAC_BEACON_CLUSTER && !b->has_rach) {
		b->kind = 0;
	}
	if (b->kind != 0) {
		b->ft_long_id = hdr->tx_addr;
	}
	return 0;
}

void mac_beacon_indicate(struct onrp_mac *mac, const struct mac_beacon *b,
			 const struct onrp_phy_rx_info *rx, uint16_t carrier)
{
	struct onrp_mac_ind ind = {.type = ONRP_MAC_IND_BEACON};

	ind.beacon = (struct onrp_mac_beacon_rx){
		.kind = b->kind,
		.ft_long_id = b->ft_long_id,
		.ft_short_id = rx->plcf.transmitter_id,
		.carrier = carrier,
		.stf_time = rx->stf_time,
		.rssi_2 = rx->rssi_2,
		.snr = rx->snr,
		.sfn = b->cb.sfn,
		.cb_period = b->kind == ONRP_MAC_BEACON_CLUSTER ? b->cb.cb_period : b->nb.cb_period,
		.nb_period = b->kind == ONRP_MAC_BEACON_CLUSTER ? b->cb.nb_period : b->nb.nb_period,
		.route_cost = b->has_route ? b->route.route_cost : ONRP_MAC_ROUTE_COST_NONE,
		.sink = b->route.sink_addr,
		.app_seq = b->has_route ? b->route.app_seq : 0U,
		.nonce = b->nonce,
		.time_to_next_us = b->nb.time_to_next_us,
		.next_channel = b->nb.next_cluster_channel,
	};
	mac->stats.beacons++;
	mac_indicate(mac, &ind);
}
