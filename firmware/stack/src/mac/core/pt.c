// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT role — FT selection and frame sync (TS 103 636-4 5.1.4):
 *
 *  SEARCH   listen on each candidate channel for one Cluster Beacon
 *           period + 2 frames (C1: the PT has the network's
 *           configuration) and note every FT of our network it hears
 *           (pt_select.c); after the last channel pick one (A1). Nothing
 *           heard: the next pass. A pledge may search every network
 *           that announces joining (5.2c): it takes the chosen one's
 *           Network ID (its own Cluster Beacon period sets the dwell, so
 *           a network with a longer one may take more passes).
 *  ACQUIRE  the pick is known from a Network Beacon only: an RX window
 *           at the Cluster Beacon time it announced.
 *  SYNCED   on the FT's grid (pt_grid.c), its Cluster Beacon windows
 *           (pt_cb.c). Synced, it associates (pt_assoc.c over pt_ra.c,
 *           5.3 / 5.8); associated, data on the allocation (pt_data.c)
 *           and the grid by T2 (pt_t2.c).
 * Continuous RX receives type 1 (beacons); HARQ (format 000) needs
 * single-shot / semi-continuous windows. One timer for all of it: the
 * earliest of the Cluster Beacon wake and the association's and data's
 * deadlines (mac_pt_timer_arm()).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define RETRY_TICKS ((uint64_t)MAC_RX_RETRY_FRAMES * ONRP_PHY_FRAME_TICKS)

static uint16_t rx_carrier(const struct onrp_mac *mac)
{
	return mac->state == ONRP_MAC_STATE_SEARCH ? mac->pt.chan[mac->pt.ch_ix] : mac->pt.ft.carrier;
}

void mac_pt_rx_open(struct onrp_mac *mac, uint64_t start, uint32_t dur)
{
	struct onrp_phy *phy = mac->env->phy;

	mac_pt_lis_before(mac, start); /* always listening ends first (4.7) */

	const struct onrp_phy_rx rx = {
		.start_time = start,
		.handle = MAC_HANDLE(mac, MAC_H_PT_RX, ++mac->pt.rx_seq),
		.duration = dur,
		.carrier = rx_carrier(mac),
		.mode = ONRP_PHY_RX_CONTINUOUS,
		/* Beacons (type 1) carry no Receiver ID: no filter, the MAC
		 * checks the Beacon header (impl.). */
		.receiver_filter = 0,
		.any_network = mac_pt_search_any(mac),
	};
	int err = onrp_phy_rx(phy, &rx);

	mac->pt.cb_open = err == 0;
	if (err) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: RX refused (%d), retrying in 1 s", err);
		mac->pt.t_cb = mac_now(mac) + RETRY_TICKS;
	}
}

static void search_listen(struct onrp_mac *mac, uint64_t now)
{
	uint32_t dwell = (mac->par.cluster_period_frames + MAC_SEARCH_EXTRA_FRAMES) *
			 ONRP_PHY_FRAME_TICKS;
	uint64_t t = mac_earliest(mac, now, ONRP_PHY_OP_RX);

	mac_pt_rx_open(mac, mac_pt_ask(mac, now, t), dwell); /* 4.5b: "route for me" first */
}

/* A search pass now, or (at > now) after a pause (4.5c, pt_lost.c). */
static void search_at(struct onrp_mac *mac, uint64_t now, uint64_t at)
{
	mac_pt_assoc_lost(mac);
	mac->par.mcs = mac->env->fixed.mcs; /* until it hears its FT (4.10) */
	mac->state = ONRP_MAC_STATE_SEARCH;
	mac->pt.ch_ix = 0;
	mac->pt.n_cand = 0;
	mac->pt.t_cb = at > now ? at : 0;
	mac_pt_search_order(mac); /* a random first channel, its backups' first (N1, 4.5c) */
	if (at <= now) {
		search_listen(mac, now);
	}
	mac_pt_timer_arm(mac);
}

void mac_pt_search(struct onrp_mac *mac, uint64_t now)
{
	search_at(mac, now, now);
}

/* A search pass is over: choose, or search again. */
static void search_done(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	int ix = mac_pt_choose(mac);

	if (ix < 0) {
		if (pt->passes++ != 0) {
			/* logged once per search */
		} else if (mac_pt_search_any(mac)) {
			mac_log(mac, ONRP_MAC_LOG_INF, "PT: no network announces joining, searching on");
		} else {
			mac_log(mac, ONRP_MAC_LOG_INF, "PT: no FT of network 0x%08x %s, searching on",
				(unsigned int)onrp_phy_network_id(mac->env->phy),
				mac->pledge ? "announces joining" : "heard");
		}
		search_at(mac, now, now + mac_pt_search_pause(mac));
		return;
	}
	pt->passes = 0;
	mac_pt_backups_take(mac, ix);
	if (pt->cand[ix].network_id != onrp_phy_network_id(mac->env->phy)) {
		/* 5.2c: the network that announces joining, from now on */
		(void)onrp_phy_network_id_set(mac->env->phy, pt->cand[ix].network_id);
	}
	/* Plan 4.10: it sends at its FT's MCS — the beacon's until the
	 * Association Response names the link's — at most its own highest. */
	mac->par.mcs = (uint8_t)ONRP_MIN(pt->cand[ix].mcs, mac->env->fixed.mcs);
	mac_pt_grid_take(mac, &pt->cand[ix]);
	mac_pt_cb_synced(mac, now);
}

void mac_pt_start(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	struct onrp_phy *phy = mac->env->phy;

	*pt = (struct onrp_mac_pt_state){0};
	(void)onrp_phy_harq_responder_set(phy, NULL, NULL); /* the PT answers in its next UL */
	if (mac->par.carrier != 0) {
		/* radio.channel: only there (C2). */
		pt->chan[0] = mac->par.carrier;
		pt->n_chan = 1;
	} else {
		pt->n_chan = (uint8_t)mac_chan_candidates(onrp_phy_caps(phy), onrp_phy_carrier(phy), 0,
							  pt->chan, ONRP_MAC_CHAN_MAX);
	}
	if (mac->pledge && mac->pledge_search.any) {
		mac_log(mac, ONRP_MAC_LOG_INF,
			"PT 0x%08x (short 0x%04x): searching every network that announces joining "
			"(%u excluded) on %u channel(s), %u ms each",
			(unsigned int)mac->long_id, onrp_phy_short_id(phy),
			mac->pledge_search.n_exclude, pt->n_chan,
			(unsigned int)((mac->par.cluster_period_frames + MAC_SEARCH_EXTRA_FRAMES) * 10U));
	} else {
		mac_log(mac, ONRP_MAC_LOG_INF,
			"PT 0x%08x (short 0x%04x): searching network 0x%08x on %u channel(s), %u ms each",
			(unsigned int)mac->long_id, onrp_phy_short_id(phy),
			(unsigned int)onrp_phy_network_id(phy), pt->n_chan,
			(unsigned int)((mac->par.cluster_period_frames + MAC_SEARCH_EXTRA_FRAMES) * 10U));
	}
	mac_pt_search(mac, now);
}

void mac_pt_on_timer(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	uint64_t now = mac_now(mac);

	mac_pt_orphan_tick(mac, now); /* H1 */
	if (mac_due(mac, pt->t_cb, now)) {
		pt->t_cb = 0;
		if (mac->state == ONRP_MAC_STATE_SEARCH) {
			search_listen(mac, now); /* a refused RX, again */
		} else {
			mac_pt_cb_open(mac);
		}
	}
	if (mac->state == ONRP_MAC_STATE_SYNCED) {
		mac_pt_mode_tick(mac, now); /* 4.5: tell the parent whether it routes */
		mac_pt_ra_tick(mac, now);
		mac_pt_assoc_tick(mac, now);
	}
	mac_pt_timer_arm(mac);
}

static void on_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_ind ind = {.type = ONRP_MAC_IND_RX_PDU};
	struct mac_beacon b;
	uint16_t carrier = rx_carrier(mac);

	if (rx->truncated || mac_rx_decode(rx->data, rx->len, onrp_phy_network_id(mac->env->phy),
					   mac_pt_search_any(mac), &ind.rx.hdr, &b) != 0) {
		mac->stats.rx_bad++;
		return;
	}
	b.network_id = (ind.rx.hdr.nid_msb24 << 8) | rx->plcf.short_network_id;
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
	mac_beacon_indicate(mac, &b, rx, carrier);
	if (mac->state == ONRP_MAC_STATE_SEARCH) {
		mac_pt_seen(mac, &b, rx, carrier);
		return;
	}
	if (b.ft_long_id != mac->pt.ft.long_id) {
		return;
	}
	if (b.kind == ONRP_MAC_BEACON_CLUSTER && !mac->pt.got) {
		ind = (struct onrp_mac_ind){.type = ONRP_MAC_IND_SYNC};
		mac_pt_grid_update(mac, &b, rx, &ind.sync);
		mac_indicate(mac, &ind);
	}
	/* RACH IE, Beacon Nonce, HARQ delay for the association (5.3.3). */
	mac_pt_ra_beacon(mac, &b, mac_pt_frame_of(mac, rx->stf_time));
}

void mac_pt_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	switch (MAC_H_KIND(evt->handle)) {
	case MAC_H_PT_RA:
	case MAC_H_PT_RESP:
		mac_pt_ra_on_evt(mac, evt);
		return;
	case MAC_H_PT_UL:
	case MAC_H_PT_DL:
		mac_pt_data_on_evt(mac, evt);
		return;
	case MAC_H_PT_LIS:
		mac_pt_lis_on_evt(mac, evt); /* always listening (4.7) */
		return;
	case MAC_H_PT_ASK:
		mac_pt_ask_on_evt(mac, evt); /* "route for me" (4.5b) */
		return;
	case MAC_H_PT_RX:
		break;
	default:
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
			mac->pt.cb_open = false;
			/* A window the radio did not run heard nothing: the
			 * same channel again later, not the end of a pass. */
			if (!mac_ran(evt->result) && evt->result != ONRP_PHY_ERR_CANCELED) {
				mac->stats.data.win_err++;
				mac_log(mac, ONRP_MAC_LOG_WRN, "PT: search window %s, again in 1 s",
					onrp_phy_result_str(evt->result));
				mac->pt.t_cb = evt->time + RETRY_TICKS;
				mac_pt_timer_arm(mac);
				break;
			}
			if (++mac->pt.ch_ix < mac->pt.n_chan && !mac_pt_backups_done(mac)) {
				search_listen(mac, evt->time);
				mac_pt_timer_arm(mac);
			} else {
				search_done(mac, evt->time);
			}
		} else {
			mac_pt_cb_done(mac, evt->result, evt->time);
		}
		break;
	default:
		break;
	}
}
