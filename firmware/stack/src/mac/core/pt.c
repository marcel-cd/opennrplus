// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT role — FT selection and frame sync (TS 103 636-4 5.1.4):
 *
 *  SEARCH   listen on each candidate channel for one Cluster Beacon
 *           period + 2 frames (C1: the PT has the network's
 *           configuration) and note every FT of our network it hears
 *           (pt_select.c); after the last channel pick one (A1). Nothing
 *           heard: the next pass.
 *  ACQUIRE  the pick is known from a Network Beacon only: an RX window
 *           at the Cluster Beacon time it announced.
 *  SYNCED   on the FT's grid (pt_grid.c): an RX window around every
 *           Cluster Beacon its period field announces; loss.max_missed
 *           misses in a row and it searches again.
 * Continuous RX receives type 1 (beacons); HARQ (format 000) needs
 * single-shot / semi-continuous windows (4.2f). No association (4.2e).
 */

#include <onrp/mac/core.h>

#include "core_priv.h"

#define SEARCH_EXTRA_FRAMES 2U
/* Retry a refused RX after 1 s. */
#define RETRY_TICKS (100U * ONRP_PHY_FRAME_TICKS)
/* The window stays open past STF + guard until the longest beacon has
 * arrived completely: a packet still arriving when an RX operation ends
 * is lost (4.2d bench test). Beacons take at most 2 slots (impl., frame
 * map in doc/stack/mac.md), plus one subslot of margin. */
#define BEACON_MAX_SUBSLOTS 4U
#define WINDOW_TAIL_TICKS ((BEACON_MAX_SUBSLOTS + 1U) * ONRP_PHY_SUBSLOT_TICKS)

static uint16_t rx_carrier(const struct onrp_mac *mac)
{
	return mac->state == ONRP_MAC_STATE_SEARCH ? mac->pt.chan[mac->pt.ch_ix] : mac->pt.ft.carrier;
}

static void rx_open(struct onrp_mac *mac, uint64_t start, uint32_t dur)
{
	struct onrp_phy *phy = mac->env->phy;
	const struct onrp_phy_rx rx = {
		.start_time = start,
		.handle = MAC_HANDLE(mac, MAC_H_PT_RX, ++mac->pt.rx_seq),
		.duration = dur,
		.carrier = rx_carrier(mac),
		.mode = ONRP_PHY_RX_CONTINUOUS,
		/* Beacons (type 1) carry no Receiver ID: no filter, the MAC
		 * checks the Beacon header (impl.). */
		.receiver_filter = 0,
	};
	int err = onrp_phy_rx(phy, &rx);

	if (err) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: RX refused (%d), retrying in 1 s", err);
		mac->env->timer_start(mac->env->ctx, mac_now(mac) + RETRY_TICKS);
	}
}

static void search_listen(struct onrp_mac *mac, uint64_t now)
{
	uint32_t dwell = (mac->par.cluster_period_frames + SEARCH_EXTRA_FRAMES) *
			 ONRP_PHY_FRAME_TICKS;

	rx_open(mac, mac_earliest(mac, now, ONRP_PHY_OP_RX), dwell);
}

static void search_begin(struct onrp_mac *mac, uint64_t now)
{
	mac->state = ONRP_MAC_STATE_SEARCH;
	mac->pt.ch_ix = 0;
	mac->pt.n_cand = 0;
	search_listen(mac, now);
}

/* Plan the window for the next beacon the radio can still make. */
static void plan_window(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_RX) + mac->env->margin;
	uint64_t t = mac_pt_grid_at(mac, pt->n_next);
	uint32_t g = mac_pt_grid_guard(mac, pt->n_next);

	while (t < earliest + g) {
		pt->n_next += pt->period;
		t = mac_pt_grid_at(mac, pt->n_next);
		g = mac_pt_grid_guard(mac, pt->n_next);
	}
	pt->expect = t;
	pt->got = false;

	uint64_t wake = t - g - mac_wake_ahead(mac, ONRP_PHY_OP_RX);

	mac->env->timer_start(mac->env->ctx, wake);
}

/* A search pass is over: choose, or search again. */
static void search_done(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	int ix = mac_pt_choose(mac);

	if (ix < 0) {
		if (pt->passes++ == 0) {
			mac_log(mac, ONRP_MAC_LOG_INF, "PT: no FT of network 0x%08x heard, searching on",
				(unsigned int)onrp_phy_network_id(mac->env->phy));
		}
		search_begin(mac, now);
		return;
	}
	pt->passes = 0;
	mac_pt_grid_take(mac, &pt->cand[ix]);
	plan_window(mac, now);
}

void mac_pt_start(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	struct onrp_phy *phy = mac->env->phy;

	*pt = (struct onrp_mac_pt_state){0};
	if (mac->par.carrier != 0) {
		/* radio.channel: only there (C2). */
		pt->chan[0] = mac->par.carrier;
		pt->n_chan = 1;
	} else {
		pt->n_chan = (uint8_t)mac_chan_candidates(onrp_phy_caps(phy), onrp_phy_carrier(phy), 0,
							  pt->chan, ONRP_MAC_CHAN_MAX);
	}
	mac_log(mac, ONRP_MAC_LOG_INF,
		"PT 0x%08x (short 0x%04x): searching network 0x%08x on %u channel(s), %u ms each",
		(unsigned int)mac->long_id, onrp_phy_short_id(phy),
		(unsigned int)onrp_phy_network_id(phy), pt->n_chan,
		(unsigned int)((mac->par.cluster_period_frames + SEARCH_EXTRA_FRAMES) * 10U));
	search_begin(mac, now);
}

void mac_pt_on_timer(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = &mac->pt;

	if (mac->state == ONRP_MAC_STATE_SEARCH) {
		search_listen(mac, mac_now(mac)); /* a refused RX, again */
		return;
	}

	uint32_t g = mac_pt_grid_guard(mac, pt->n_next);

	rx_open(mac, pt->expect - g, 2U * g + WINDOW_TAIL_TICKS);
}

/* A window closed. */
static void window_done(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;

	if (pt->got) {
		pt->missed = 0;
	} else {
		pt->missed++;
		mac->stats.missed++;
		mac_log(mac, ONRP_MAC_LOG_DBG, "PT: Cluster Beacon missed (%u in a row)", pt->missed);
	}
	if (pt->missed >= mac->cfg.loss.max_missed) {
		struct onrp_mac_ind ind = {
			.type = ONRP_MAC_IND_SYNC,
			.sync = {
				.event = ONRP_MAC_SYNC_LOST,
				.ft_long_id = pt->ft.long_id,
				.ft_short_id = pt->ft.short_id,
				.carrier = pt->ft.carrier,
				.missed = pt->missed,
			},
		};

		mac->stats.lost++;
		mac_indicate(mac, &ind);
		search_begin(mac, now);
		return;
	}
	pt->n_next += pt->period;
	plan_window(mac, now);
}

static void on_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_ind ind = {.type = ONRP_MAC_IND_RX_PDU};
	struct mac_beacon b;
	uint16_t carrier = rx_carrier(mac);

	if (rx->truncated ||
	    mac_rx_decode(rx->data, rx->len, onrp_phy_network_id(mac->env->phy), &ind.rx.hdr, &b) != 0) {
		mac->stats.rx_bad++;
		return;
	}
	ind.rx.stf_time = rx->stf_time;
	ind.rx.rssi_2 = rx->rssi_2;
	ind.rx.snr = rx->snr;
	ind.rx.tx_short_id = rx->plcf.transmitter_id;
	ind.rx.carrier = carrier;
	ind.rx.plcf_type = rx->plcf.type;
	ind.rx.pdu = rx->data;
	ind.rx.len = rx->len;
	mac->stats.rx++;
	mac_indicate(mac, &ind);
	if (b.kind == 0) {
		return;
	}

	ind = (struct onrp_mac_ind){.type = ONRP_MAC_IND_BEACON};
	ind.beacon = (struct onrp_mac_beacon_rx){
		.kind = b.kind,
		.ft_long_id = b.ft_long_id,
		.ft_short_id = rx->plcf.transmitter_id,
		.carrier = carrier,
		.stf_time = rx->stf_time,
		.rssi_2 = rx->rssi_2,
		.snr = rx->snr,
		.sfn = b.cb.sfn,
		.cb_period = b.kind == ONRP_MAC_BEACON_CLUSTER ? b.cb.cb_period : b.nb.cb_period,
		.nb_period = b.kind == ONRP_MAC_BEACON_CLUSTER ? b.cb.nb_period : b.nb.nb_period,
		.route_cost = b.has_route ? b.route.route_cost : ONRP_MAC_ROUTE_COST_NONE,
		.sink = b.route.sink_addr,
		.nonce = b.nonce,
		.time_to_next_us = b.nb.time_to_next_us,
		.next_channel = b.nb.next_cluster_channel,
	};
	mac->stats.beacons++;
	mac_indicate(mac, &ind);

	if (mac->state == ONRP_MAC_STATE_SEARCH) {
		mac_pt_seen(mac, &b, rx, carrier);
	} else if (b.kind == ONRP_MAC_BEACON_CLUSTER && b.ft_long_id == mac->pt.ft.long_id &&
		   !mac->pt.got) {
		ind = (struct onrp_mac_ind){.type = ONRP_MAC_IND_SYNC};
		mac_pt_grid_update(mac, &b, rx, &ind.sync);
		mac_indicate(mac, &ind);
	}
}

void mac_pt_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	if (MAC_H_KIND(evt->handle) != MAC_H_PT_RX) {
		return;
	}
	switch (evt->type) {
	case ONRP_PHY_EVT_RX:
		on_rx(mac, &evt->rx);
		break;
	case ONRP_PHY_EVT_RX_ERR:
		mac->stats.rx_err++;
		break;
	case ONRP_PHY_EVT_OP_DONE:
		/* Only the window opened last moves the state on. */
		if (MAC_H_SEQ(evt->handle) != (mac->pt.rx_seq & 0xFFFFFFU)) {
			break;
		}
		if (mac->state == ONRP_MAC_STATE_SEARCH) {
			if (++mac->pt.ch_ix < mac->pt.n_chan) {
				search_listen(mac, evt->time);
			} else {
				search_done(mac, evt->time);
			}
		} else {
			window_done(mac, evt->time);
		}
		break;
	default:
		break;
	}
}
