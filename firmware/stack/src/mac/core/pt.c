// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT role (4.2c skeleton): listen in back-to-back windows and
 * report every decoded MAC PDU upwards. Continuous RX receives type 1
 * and type 2 format 001 packets, which is all an FT broadcasts; HARQ
 * (format 000) needs single-shot / semi-continuous windows (4.2f).
 */

#include <onrp/mac/core.h>

#include "core_priv.h"

/* Retry a refused RX after this long. */
#define PT_RETRY_TICKS ONRP_PHY_FRAME_TICKS

static void pt_listen(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_phy *phy = mac->env->phy;
	const struct onrp_phy_rx rx = {
		.start_time = mac_earliest(mac, now, ONRP_PHY_OP_RX),
		.handle = MAC_HANDLE(mac, MAC_H_PT_RX, ++mac->pt.rx_seq),
		.duration = MAC_PT_LISTEN_TICKS,
		.carrier = mac->par.carrier,
		.mode = ONRP_PHY_RX_CONTINUOUS,
		/* Our Short RD ID; broadcasts pass too. */
		.receiver_filter = onrp_phy_short_id(phy),
	};
	int err = onrp_phy_rx(phy, &rx);

	if (err) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: RX refused (%d), retrying", err);
		mac->env->timer_start(mac->env->ctx, now + PT_RETRY_TICKS);
	}
}

static void pt_on_rx(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	const struct onrp_phy_rx_info *rx = &evt->rx;
	struct onrp_mac_ind ind = {.type = ONRP_MAC_IND_RX_PDU};
	struct onrp_mac_rx_pdu *r = &ind.rx;

	if (rx->truncated || mac_pdu_decode(rx->data, rx->len, r) != 0) {
		mac->stats.rx_bad++;
		return;
	}
	r->stf_time = rx->stf_time;
	r->rssi_2 = rx->rssi_2;
	r->snr = rx->snr;
	r->tx_short_id = rx->plcf.transmitter_id;
	r->plcf_type = rx->plcf.type;
	r->pdu = rx->data;
	r->len = rx->len;
	mac->stats.rx++;
	mac_indicate(mac, &ind);
}

void mac_pt_start(struct onrp_mac *mac, uint64_t now)
{
	mac_log(mac, ONRP_MAC_LOG_INF, "PT 0x%08x (short 0x%04x): listening",
		(unsigned int)mac->long_id, onrp_phy_short_id(mac->env->phy));
	pt_listen(mac, now);
}

void mac_pt_on_timer(struct onrp_mac *mac)
{
	pt_listen(mac, mac->env->now(mac->env->ctx));
}

void mac_pt_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	if (MAC_H_KIND(evt->handle) != MAC_H_PT_RX) {
		return;
	}
	switch (evt->type) {
	case ONRP_PHY_EVT_RX:
		pt_on_rx(mac, evt);
		break;
	case ONRP_PHY_EVT_RX_ERR:
		mac->stats.rx_err++;
		break;
	case ONRP_PHY_EVT_OP_DONE:
		/* The current window closed: open the next one. */
		if (MAC_H_SEQ(evt->handle) == (mac->pt.rx_seq & 0xFFFFFFU)) {
			pt_listen(mac, evt->time);
		}
		break;
	default:
		break;
	}
}
