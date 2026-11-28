// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT role: channel, frame grid, beacon schedule, TX.
 *
 *  1. Channel: radio.channel if set, else the background scan
 *     (ft_scan.c, TS 103 636-4 5.1.2); scanStatusValid (300 s) then
 *     starts a re-scan between the beacons.
 *  2. Grid: the FT picks its phase itself (the spec leaves FT timing to
 *     the FT; impl.: one frame after the earliest TX once the channel is
 *     known). Frame n starts at frame0 + n frames, SFN = n mod 256.
 *  3. Beacons (doc/stack/mac.md, frame map; built in ft_beacon.c), PLCF
 *     type 1 (5.2.3) at slot 0 — the packet starts with the frame (cl.
 *     6.4.2.3, no Frame Offset):
 *       Cluster Beacon  every cluster period from frame 0. The next one
 *                       comes where the last one's period field said, so
 *                       a new period (C2) applies after it;
 *       Network Beacon  every network period, the first halfway between
 *                       the first two Cluster Beacons (impl.); a frame
 *                       with a Cluster Beacon carries only that.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "core_priv.h"

uint64_t mac_ft_frame_time(const struct onrp_mac *mac, uint32_t n)
{
	return mac->ft.frame0 + (uint64_t)n * ONRP_PHY_FRAME_TICKS;
}

/* The next beacon: its frame and kind (a Cluster Beacon wins a tie). */
static uint32_t next_beacon(const struct onrp_mac *mac, uint8_t *kind)
{
	if (mac->ft.next_nb < mac->ft.next_cb) {
		*kind = ONRP_MAC_BEACON_NETWORK;
		return mac->ft.next_nb;
	}
	*kind = ONRP_MAC_BEACON_CLUSTER;
	return mac->ft.next_cb;
}

/* Past the beacon of `kind` in frame f: the periods it signalled. */
static void advance(struct onrp_mac *mac, uint8_t kind, uint32_t f)
{
	uint32_t np = mac->par.network_period_frames;

	if (kind == ONRP_MAC_BEACON_CLUSTER) {
		mac->ft.next_cb = f + mac->par.cluster_period_frames;
		while (mac->ft.next_nb <= f) {
			mac->ft.next_nb += np; /* shared the frame: skipped */
		}
	} else {
		mac->ft.next_nb = f + np;
	}
}

/* Frame f carries a beacon (scheduled, or a repetition of one). */
static bool beacon_in(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_ft_state *ft = &mac->ft;

	return (ft->tx_busy && f == ft->tx_frame) ||
	       (f >= ft->next_cb && (f - ft->next_cb) % mac->par.cluster_period_frames == 0) ||
	       (f >= ft->next_nb && (f - ft->next_nb) % mac->par.network_period_frames == 0);
}

uint32_t mac_ft_quiet_frame(const struct onrp_mac *mac, uint64_t t)
{
	uint64_t d = t > mac->ft.frame0 ? t - mac->ft.frame0 : 0;
	uint32_t f = (uint32_t)((d + ONRP_PHY_FRAME_TICKS - 1U) / ONRP_PHY_FRAME_TICKS);

	while (beacon_in(mac, f) || beacon_in(mac, f + 1U)) {
		f++;
	}
	return f;
}

static void ft_arm(struct onrp_mac *mac)
{
	uint8_t kind;
	uint64_t t = mac_ft_frame_time(mac, next_beacon(mac, &kind));
	uint64_t ahead = mac_wake_ahead(mac, ONRP_PHY_OP_TX);

	mac->env->timer_start(mac->env->ctx, t > ahead ? t - ahead : 0);
}

static void ft_send(struct onrp_mac *mac, uint8_t kind, uint32_t f)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	/* Access Token (5.8.2, impl.): a fresh random Beacon Nonce in
	 * every beacon; the FT accepts the last ONRP_MAC_NONCES (4.2e). */
	uint32_t nonce = mac->env->random(mac->env->ctx);

	for (unsigned int i = ONRP_MAC_NONCES - 1U; i > 0; i--) {
		ft->nonce[i] = ft->nonce[i - 1U];
	}
	ft->nonce[0] = nonce;

	int len = mac_ft_beacon_build(mac, kind, f, nonce, ft->buf, sizeof(ft->buf));

	if (len < 0) {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_ERR, "beacon for frame %u: build failed (%d)",
			(unsigned int)f, len);
		return;
	}

	const struct onrp_phy_tx tx = {
		.start_time = mac_ft_frame_time(mac, f),
		.handle = MAC_HANDLE(mac, MAC_H_FT_TX, ++ft->seq),
		.carrier = ft->carrier,
		.mcs = mac->par.mcs,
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
}

void mac_ft_begin(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	uint32_t half = mac->par.cluster_period_frames / 2U;

	ft->frame0 = mac_earliest(mac, now, ONRP_PHY_OP_TX) + mac->env->margin +
		     ONRP_PHY_FRAME_TICKS;
	ft->next_cb = 0;
	ft->next_nb = half != 0 ? half : mac->par.network_period_frames;
	ft->tx_busy = false;
	mac->state = ONRP_MAC_STATE_BEACON;
	/* TS 103 636-4 5.5.1: HARQ feedback is timed in the receiver's
	 * subslot grid; the FT's grid starts at its frame 0. */
	(void)onrp_phy_harq_timing_set(mac->env->phy, ft->frame0,
				       onrp_phy_caps(mac->env->phy)->harq_delay);

	mac_log(mac, ONRP_MAC_LOG_INF,
		"FT 0x%08x (short 0x%04x) on channel %u: Cluster Beacon every %u frames, "
		"Network Beacon every %u, MCS%u, power code %u",
		(unsigned int)mac->long_id, onrp_phy_short_id(mac->env->phy), ft->carrier,
		(unsigned int)mac->par.cluster_period_frames,
		(unsigned int)mac->par.network_period_frames, mac->par.mcs,
		mac->par.tx_power_code);
	ft_arm(mac);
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
	struct onrp_mac_ft_state *ft = &mac->ft;
	uint16_t want = mac->par.carrier;

	ft->tx_busy = false;
	ft->rescan = false;
	ft->scanned = false;
	ft->seq = 0;
	if (want != 0 && carrier_ok(onrp_phy_caps(mac->env->phy), want)) {
		/* radio.channel overrides the scan (doc/stack/mac.md, C2). */
		ft->carrier = want;
		mac_ft_channel_indicate(mac, NULL);
		mac_ft_begin(mac, now);
		return;
	}
	if (want != 0) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "radio.channel %u: not in the radio's bands, scanning",
			want);
	}
	mac->state = ONRP_MAC_STATE_SCAN;
	mac_ft_scan_start(mac, now, false);
}

void mac_ft_on_timer(struct onrp_mac *mac)
{
	if (mac->state != ONRP_MAC_STATE_BEACON) {
		return;
	}

	uint64_t now = mac_now(mac);
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_TX);
	uint8_t kind;
	uint32_t f = next_beacon(mac, &kind);

	/* Ran late: skip what the radio can no longer make. */
	while (mac_ft_frame_time(mac, f) < earliest) {
		advance(mac, kind, f);
		mac->stats.late++;
		f = next_beacon(mac, &kind);
	}
	if (mac->ft.tx_busy) {
		mac->stats.late++; /* the previous one still holds buf */
	} else {
		ft_send(mac, kind, f);
	}
	advance(mac, kind, f);
	/* 5.1.2 step 6: re-measure once scanStatusValid has run out. */
	if (mac->ft.scanned && !mac->ft.rescan && now >= mac->ft.scan_valid_until) {
		mac_ft_scan_start(mac, now, true);
	}
	ft_arm(mac);
}

static void tx_done(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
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
	case MAC_H_FT_TX:
		if (evt->type == ONRP_PHY_EVT_OP_DONE &&
		    MAC_H_SEQ(evt->handle) == (mac->ft.seq & 0xFFFFFFU)) {
			tx_done(mac, evt);
		}
		break;
	default:
		break;
	}
}
