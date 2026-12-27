// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: always listening (doc/architecture.org
 * "Airtime rules") when the FT gave its link so (the OpenNR+ airtime
 * IE, always_listen): the FT sends it a DL TB at once (ft_ra.c).
 *
 *  - Between its other operations — Cluster Beacon windows, random
 *    access, occurrences — a continuous RX to its Short RD ID, ending the
 *    radio's gap before the next one planned; one planned later than it
 *    started ends it (cancelled) before that is handed to the radio.
 *  - What the FT sends there (PLCF format 001: a continuous RX does not
 *    receive format 000): opened as a DL on the allocation; a DL TB
 *    wants our feedback, which goes in the next uplink (by random
 *    access at once: pt_ra_data.c). A broadcast there: "route for me"
 *    (pt_ask.c); its parent's in the broadcast window: such
 *    a PT opens no RX of its own for that window.
 *  - Not while the node routes or is asked to: its FT has the gaps (T3).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)
/* A window shorter than this is not worth opening (impl.). */
#define LIS_MIN (4U * S)

bool mac_pt_lis_wanted(const struct onrp_mac *mac)
{
	return mac->state == ONRP_MAC_STATE_SYNCED && mac->pt->as.state == ONRP_MAC_ASSOC_DONE &&
	       mac->pt->lk.always_listen && mac_pt_ask_listens(mac);
}

/* The radio has another operation of ours. */
static bool busy(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_state *pt = mac->pt;

	return pt->cb_open || pt->ra.on_air || pt->ra.rx_open || pt->d.occ_ul || pt->d.occ_rx ||
	       pt->win.open;
}

/* Where the next planned operation starts (its gap and margin taken
 * off); UINT64_MAX: none. */
static uint64_t next_op(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_state *pt = mac->pt;
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);
	uint32_t gap = c->timing_valid ? c->timing[onrp_phy_profile(mac->env->phy)].gap : 0;
	uint64_t at = UINT64_MAX, lo, hi;

	if (mac_pt_cb_window(mac, &lo, &hi)) {
		at = lo; /* gap and margin included */
	}
	if (pt->ra.job != MAC_RA_NONE) {
		/* Planned: its LBT; to be planned: now. */
		lo = pt->ra.need_plan || pt->ra.wake == 0 ? 0 : pt->ra.tx_time - MAC_STF_GI_TICKS;
		at = ONRP_MIN(at, lo > gap + mac->env->margin ? lo - gap - mac->env->margin : 0);
	}
	if (pt->d.occ_wake != 0) {
		lo = pt->d.occ_lo;
		at = ONRP_MIN(at, lo > gap + mac->env->margin ? lo - gap - mac->env->margin : 0);
	}
	return at;
}

void mac_pt_lis_before(struct onrp_mac *mac, uint64_t t)
{
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);
	uint32_t gap = c->timing_valid ? c->timing[onrp_phy_profile(mac->env->phy)].gap : 0;

	if (mac->pt->d.lis_open && mac->pt->d.lis_end + gap > t) {
		mac_pt_lis_stop(mac);
	}
}

void mac_pt_lis_stop(struct onrp_mac *mac)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	if (d->lis_open) {
		(void)onrp_phy_cancel(mac->env->phy, MAC_HANDLE(mac, MAC_H_PT_LIS, d->lis_seq));
		d->lis_seq++; /* its OP_DONE is ignored */
		d->lis_open = false;
	}
}

void mac_pt_lis_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;
	uint64_t end = next_op(mac);
	uint64_t start = mac_earliest(mac, now, ONRP_PHY_OP_RX);

	if (!mac_pt_lis_wanted(mac)) {
		mac_pt_lis_stop(mac);
		d->lis_wake = 0;
		return;
	}
	if (d->lis_open) {
		if (end < d->lis_end) {
			mac_pt_lis_stop(mac); /* something new comes first */
		}
		return;
	}
	if (busy(mac) || (d->lis_wake != 0 && !mac_due(mac, d->lis_wake, now))) {
		return;
	}
	d->lis_wake = 0;
	/* At most a Cluster Beacon period at a time (no next operation:
	 * keep-alive by random access comes within UL_PERIOD anyway). */
	end = ONRP_MIN(end, start + (uint64_t)mac->pt->period * ONRP_PHY_FRAME_TICKS);
	/* F1: its FT's cell changes the channel in there — up to that
	 * frame, the next window on the new one. */
	if (mac->pt->mv_on && start < mac_pt_frame_start(mac, mac->pt->mv_frame)) {
		end = ONRP_MIN(end, mac_pt_frame_start(mac, mac->pt->mv_frame));
	}
	if (end < start + LIS_MIN) {
		d->lis_wake = end == UINT64_MAX ? 0 : start + LIS_MIN; /* after that one */
		return;
	}

	const struct onrp_phy_rx rx = {
		.start_time = start,
		.handle = MAC_HANDLE(mac, MAC_H_PT_LIS, ++d->lis_seq),
		.duration = (uint32_t)ONRP_MIN(end - start, (uint64_t)UINT32_MAX),
		.carrier = mac_pt_carrier(mac, start),
		.mode = ONRP_PHY_RX_CONTINUOUS,
		.receiver_filter = onrp_phy_short_id(mac->env->phy),
	};

	if (onrp_phy_rx(mac->env->phy, &rx) == 0) {
		d->lis_open = true;
		d->lis_end = end;
	} else {
		d->lis_wake = start + ONRP_PHY_FRAME_TICKS; /* refused: a frame on */
	}
}

static void lis_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx, uint64_t now)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;
	bool sdu = false;
	int got;

	/* Its parent's broadcast window (PLCF type 1): heard here. */
	if (rx->plcf.type == ONRP_PHY_PLCF_TYPE_1 &&
	    rx->plcf.transmitter_id == mac->pt->ft.short_id) {
		mac_pt_win_rx(mac, rx, now);
		return;
	}
	/* A broadcast: "route for me" (pt_ask.c). */
	if (rx->plcf.type == ONRP_PHY_PLCF_TYPE_2 &&
	    rx->plcf.receiver_id == ONRP_PHY_SHORT_ID_BROADCAST) {
		mac_pt_ask_heard(mac, rx);
		return;
	}
	/* Else only the FT's unicast to us (its beacons come here too). */
	if (rx->plcf.type != ONRP_PHY_PLCF_TYPE_2 || rx->plcf.transmitter_id != mac->pt->ft.short_id ||
	    rx->plcf.receiver_id != onrp_phy_short_id(mac->env->phy) ||
	    mac->pt->as.state != ONRP_MAC_ASSOC_DONE) {
		return;
	}
	got = mac_pt_dl_open(mac, rx, now, &sdu);
	if (mac->pt->as.state != ONRP_MAC_ASSOC_DONE) {
		return; /* it released us */
	}
	if (sdu || got == MAC_DL_DUP) {
		d->fb_pending = true;
		d->fb_process = MAC_DL_PROCESS;
		d->fb_ack = true;
		mac_pt_ra_data_tick(mac, now); /* the feedback goes now */
	}
}

void mac_pt_lis_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	if (MAC_H_SEQ(evt->handle) != (d->lis_seq & 0xFFFFFFU)) {
		return;
	}
	if (evt->type == ONRP_PHY_EVT_RX) {
		lis_rx(mac, &evt->rx, evt->time);
	} else if (evt->type == ONRP_PHY_EVT_RX_ERR) {
		mac->stats.rx_err++;
	} else if (evt->type == ONRP_PHY_EVT_OP_DONE) {
		bool failed = !mac_ran(evt->result) && evt->result != ONRP_PHY_ERR_CANCELED;

		d->lis_open = false;
		/* The radio did not run it (a channel it does not have, a
		 * fault): the next one a frame on, as after one it refused —
		 * at once it would fail again, and again, without an end. */
		d->lis_wake = failed ? evt->time + ONRP_PHY_FRAME_TICKS : 0;
		mac->stats.data.win_err += failed;
	}
	mac_pt_timer_arm(mac);
}

uint64_t mac_pt_lis_wake(struct onrp_mac *mac)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	if (!mac_pt_lis_wanted(mac) || d->lis_open || busy(mac)) {
		return 0;
	}
	if (d->lis_wake == 0) {
		d->lis_wake = mac_now(mac); /* idle: open one now */
	}
	return d->lis_wake;
}
