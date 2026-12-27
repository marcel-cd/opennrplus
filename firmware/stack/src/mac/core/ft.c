// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT role: channel, frame grid, beacon schedule, TX.
 *
 *  1. Channel: radio.channel if set, else the background scan
 *     (ft_scan.c, TS 103 636-4 5.1.2); scanStatusValid (300 s) then
 *     starts a re-scan between the beacons.
 *  2. Grid: the FT picks its phase itself (the spec leaves FT timing to
 *     the FT; impl.: two frames after the earliest operation once the
 *     channel is known, room for the last-minute scan of frame -2, 5.1.3).
 *     Frame n starts at frame0 + n frames, SFN = n mod 256.
 *  3. Beacons (doc/stack/mac.org, frame map; built in ft_beacon.c), PLCF
 *     type 1 (5.2.3) at slot 0 — the packet starts with the frame (cl.
 *     6.4.2.3, no Frame Offset):
 *       Cluster Beacon  every cluster period from frame 0. The next one
 *                       comes where the last one's period field said, so
 *                       a new period (C2) applies after it;
 *       Network Beacon  every network period, the first halfway between
 *                       the first two Cluster Beacons (impl.); a frame
 *                       with a Cluster Beacon carries only that.
 *  4. Everything else a frame holds (door, last-minute scan, unicast
 *     TX) and the timer: ft_work.c.
 */

#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

uint64_t mac_ft_frame_time(const struct onrp_mac *mac, uint32_t n)
{
	const struct onrp_mac_ft_anchor *a = &mac->ft->anc;
	int64_t span = ((int64_t)n - (int64_t)a->frame) * (int64_t)ONRP_PHY_FRAME_TICKS;

	/* The anchor's rate (a router's: its parent's, ft_follow.c). */
	return a->t + (uint64_t)(span + span * a->ppb / 1000000000LL);
}

/* The next beacon: its frame and kind (a Cluster Beacon wins a tie). */
uint32_t mac_ft_beacon_next(const struct onrp_mac *mac, uint8_t *kind)
{
	if (mac->ft->next_nb < mac->ft->next_cb) {
		*kind = ONRP_MAC_BEACON_NETWORK;
		return mac->ft->next_nb;
	}
	*kind = ONRP_MAC_BEACON_CLUSTER;
	return mac->ft->next_cb;
}

/* Past the beacon of `kind` in frame f: the periods it signalled. */
static void advance(struct onrp_mac *mac, uint8_t kind, uint32_t f)
{
	uint32_t np = mac->par.network_period_frames;

	if (kind == ONRP_MAC_BEACON_CLUSTER) {
		mac->ft->next_cb = f + mac->par.cluster_period_frames;
		while (mac->ft->next_nb <= f) {
			mac->ft->next_nb += np; /* shared the frame: skipped */
		}
	} else {
		mac->ft->next_nb = f + np;
	}
}

bool mac_ft_beacon_in(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_ft_state *ft = mac->ft;

	return (ft->tx_busy && f == ft->tx_frame) ||
	       (f >= ft->next_cb && (f - ft->next_cb) % mac->par.cluster_period_frames == 0) ||
	       (f >= ft->next_nb && (f - ft->next_nb) % mac->par.network_period_frames == 0);
}

static void ft_send(struct onrp_mac *mac, uint8_t kind, uint32_t f)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	/* Access Token (5.8.2, impl.): a fresh random Beacon Nonce in
	 * every beacon; the FT accepts the last ONRP_MAC_NONCES. */
	uint32_t nonce = mac->env->random(mac->env->ctx);

	for (unsigned int i = ONRP_MAC_NONCES - 1U; i > 0; i--) {
		ft->nonce[i] = ft->nonce[i - 1U];
	}
	ft->nonce[0] = nonce;

	/* 5.3.2: the door it announces leaves out busy subslots. */
	if (kind == ONRP_MAC_BEACON_CLUSTER) {
		mac_ft_door_announce(mac, &ft->fm.door_ann_start, &ft->fm.door_ann_len);
	}

	(void)mac_ft_join_on(mac, mac_now(mac)); /* J2: closed once its time is up */

	int len = mac_ft_beacon_build(mac, kind, f, nonce, ft->buf, sizeof(ft->buf));

	if (len < 0) {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_ERR, "beacon for frame %u: build failed (%d)",
			(unsigned int)f, len);
		return;
	}

	ft->seq = (ft->seq + 1U) & (MAC_WIN_SEQ - 1U); /* above: the broadcast window's */

	const struct onrp_phy_tx tx = {
		.start_time = mac_ft_frame_time(mac, f),
		.handle = MAC_HANDLE(mac, MAC_H_FT_TX, ft->seq),
		.carrier = mac_ft_carrier(mac, f),
		.mcs = mac_sig_mcs(mac), /* every node must hear it */
		.tx_power = mac->par.tx_power_code,
		.hdr = ONRP_PHY_HDR_T1, /* beacons: PLCF type 1 (5.2.3, 6.2.1) */
		.data = ft->buf,
		.len = (uint16_t)len,
	};
	int err = onrp_phy_tx(mac->env->phy, &tx);

	if (err) {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "beacon for frame %u: scheduling failed (%d)",
			(unsigned int)f, err);
		return;
	}
	ft->tx_busy = true;
	ft->tx_kind = kind;
	ft->tx_frame = f;
	if (kind == ONRP_MAC_BEACON_NETWORK) {
		mac_ft_nbc_send(mac, f); /* on the network's beacon channel too (5.1.5) */
	}
}

void mac_ft_begin(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	uint32_t half = mac->par.cluster_period_frames / 2U;
	uint64_t from = mac_earliest(mac, now, ONRP_PHY_OP_RSSI) + mac->env->margin +
			2U * ONRP_PHY_FRAME_TICKS;

	/* A router (rule T3): its cell planned once its PT has the parent's
	 * slot; until then, and while no plan fits that slot (a leaf), it
	 * asks again (a new slot may fit). */
	if (ft->follow != NULL &&
	    (!mac_ft_follow_ready(mac) || mac_ft_follow_begin(mac, from) != 0)) {
		ft->wait = true;
		mac->state = ONRP_MAC_STATE_SCAN; /* channel chosen, not beaconing */
		mac->env->timer_start(mac->env->ctx, now + mac_ft_follow_wait());
		return;
	}
	ft->wait = false;
	if (ft->follow == NULL) {
		ft->anc = (struct onrp_mac_ft_anchor){.frame = 0, .t = from};
		ft->next_nb = half != 0 ? half : mac->par.network_period_frames;
		ft->door_phase = mac_ft_door_start(mac); /* N1 */
	}
	ft->frame0 = mac_ft_frame_time(mac, 0);
	ft->next_cb = 0;
	ft->tx_busy = false;
	ft->nbc_busy = false;
	ft->xg.valid = false; /* a new grid: the update's region anew */
	mac_ft_xtx_reset(mac);
	mac->state = ONRP_MAC_STATE_BEACON;
	/* TS 103 636-4 5.5.1: HARQ feedback is timed in the receiver's
	 * subslot grid; the FT's grid starts at its frame 0. */
	(void)onrp_phy_harq_timing_set(mac->env->phy, ft->frame0,
				       onrp_phy_caps(mac->env->phy)->harq_delay);
	/* Children's uplinks are answered by the fast path. */
	(void)onrp_phy_harq_responder_set(mac->env->phy, mac_ft_harq_responder, mac);

	mac_log(mac, ONRP_MAC_LOG_INF,
		"FT 0x%08x (short 0x%04x) on channel %u: Cluster Beacon every %u frames, "
		"Network Beacon every %u, at MCS%u; data up to MCS%u per link, power code %u",
		(unsigned int)mac->long_id, onrp_phy_short_id(mac->env->phy), ft->carrier,
		(unsigned int)mac->par.cluster_period_frames,
		(unsigned int)mac->par.network_period_frames, mac_sig_mcs(mac), mac->par.mcs,
		mac->par.tx_power_code);
	mac_ft_work_begin(mac);
	mac_ft_win_follow(mac); /* a router: its parent's window is on already */
}

/* radio.channel is one the radio has. */
static bool carrier_ok(const struct onrp_phy_caps *c, uint16_t carrier)
{
	for (int i = 0; i < c->band_count && i < ONRP_PHY_CAPS_BANDS; i++) {
		if (carrier >= c->band[i].carrier_min && carrier <= c->band[i].carrier_max) {
			return true;
		}
	}
	return c->band_count == 0;
}

void mac_ft_start(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	uint16_t want = mac->par.carrier;

	ft->tx_busy = false;
	ft->rescan = false;
	ft->scanned = false;
	ft->wait = false; /* nothing of a run before waits on the timer */
	ft->scan_wait = false;
	ft->scan_again = 0;
	ft->seq = 0;
	(void)onrp_phy_harq_responder_set(mac->env->phy, NULL, NULL);
	memset(ft->utx, 0, sizeof(ft->utx));
	memset(ft->child, 0, sizeof(ft->child));
	ft->route_next = 0;
	ft->by_need = false; /* a new cell: its children are new (E1) */
	ft->noroute_at = 0; /* H1: a new cell, on its PT's route (E1) */
	ft->letgo_at = 0;
	memset(ft->dlq, 0, sizeof(ft->dlq));
	memset(&ft->win, 0, sizeof(ft->win)); /* no broadcast window */
	ft->t2_valid = false;
	ft->fm = (struct onrp_mac_fmap_info){0};
	/* 5.9.1.1: a true random start for the counter of the rejects. */
	onrp_sec_tx_init(&ft->anon_tx, mac->env->random(mac->env->ctx),
			 (uint16_t)mac->env->random(mac->env->ctx));
	/* The broadcast window's: one for all its windows. */
	onrp_sec_tx_init(&ft->win.ctr, mac->env->random(mac->env->ctx),
			 (uint16_t)mac->env->random(mac->env->ctx));
	if (want != 0 && carrier_ok(onrp_phy_caps(mac->env->phy), want)) {
		/* radio.channel overrides the scan (doc/stack/mac.org, C2). */
		ft->carrier = want;
		mac_ft_channel_indicate(mac, NULL);
		mac_ft_begin(mac, now);
		return;
	}
	if (want != 0) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "radio.channel %u: not in the radio's bands, scanning",
			want);
	}
	mac_ft_follow_prepare(mac, now); /* a router: its PT's slot kept free */
	ft->carrier = 0; /* its PT says it routes once the scan chose */
	mac->state = ONRP_MAC_STATE_SCAN;
	mac_ft_scan_start(mac, now, false);
}

void mac_ft_beacon_due(struct onrp_mac *mac, uint64_t now, uint32_t upto)
{
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_TX);
	uint8_t kind;
	uint32_t f = mac_ft_beacon_next(mac, &kind);

	/* Ran late: skip what the radio can no longer make. */
	while (mac_ft_frame_time(mac, f) < earliest) {
		advance(mac, kind, f);
		mac->stats.late++;
		mac->stats.late_beacon++;
		f = mac_ft_beacon_next(mac, &kind);
	}
	if (f > upto) {
		return;
	}
	if (mac->ft->tx_busy) {
		mac->stats.late++; /* the previous one still holds buf */
		mac->stats.late_beacon++;
	} else {
		ft_send(mac, kind, f);
	}
	advance(mac, kind, f);
}

static void tx_done(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_TX_DONE,
		.tx = {
			.kind = ft->tx_kind,
			.frame = ft->tx_frame,
			.start_time = mac_ft_frame_time(mac, ft->tx_frame),
			.result = evt->result,
		},
	};

	ft->tx_busy = false;
	if (evt->result == ONRP_PHY_OK) {
		mac->stats.tx++;
	} else {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "beacon frame %u: TX %s", (unsigned int)ft->tx_frame,
			onrp_phy_result_str(evt->result));
	}
	mac_indicate(mac, &ind);
}

void mac_ft_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	switch (MAC_H_KIND(evt->handle)) {
	case MAC_H_FT_SCAN:
		mac_ft_scan_on_evt(mac, evt);
		break;
	case MAC_H_FT_DOOR:
		mac_ft_door_on_evt(mac, evt);
		break;
	case MAC_H_FT_LMS:
		mac_ft_lms_on_evt(mac, evt);
		break;
	case MAC_H_FT_UTX:
		mac_ft_utx_on_evt(mac, evt);
		break;
	case MAC_H_FT_UL:
	case MAC_H_FT_RESP:
	case MAC_H_FT_DLO:
		mac_ft_data_on_evt(mac, evt);
		break;
	case MAC_H_FT_TX:
		if ((MAC_H_SEQ(evt->handle) & MAC_NBC_SEQ) != 0) {
			mac_ft_nbc_on_evt(mac, evt);
		} else if ((MAC_H_SEQ(evt->handle) & MAC_WIN_SEQ) != 0) {
			mac_ft_win_on_evt(mac, evt); /* its broadcast window */
		} else if (evt->type == ONRP_PHY_EVT_OP_DONE &&
		    MAC_H_SEQ(evt->handle) == (mac->ft->seq & 0xFFFFFFU)) {
			tx_done(mac, evt);
		}
		break;
	default:
		break;
	}
}
