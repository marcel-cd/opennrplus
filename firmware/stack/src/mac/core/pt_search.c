// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the search for an FT (TS 103 636-4 5.1.4).
 *
 *  - A pass: on each candidate channel one Cluster Beacon period + 2
 *    frames (C1: the PT has the network's configuration), every FT
 *    heard noted (pt_select.c); after the last channel the choice (A1).
 *    Nothing heard: the next pass after a pause (pt_lost.c). A
 *    pledge may search every network that announces joining: it
 *    takes the chosen one's Network ID (its own Cluster Beacon period
 *    sets the dwell, so a network with a longer one may take more
 *    passes).
 *  - A router's PT while its cell runs (rule T3 a): a channel's window
 *    in the parts its FT grants (ft_claim.c), each at least a beacon
 *    long; "route for me" before the first part it fits in.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define RETRY_TICKS ((uint64_t)MAC_RX_RETRY_FRAMES * ONRP_PHY_FRAME_TICKS)
/* A stretch of a search window worth opening: a beacon fits (T3 a). */
#define PART_MIN    (8U * (uint64_t)ONRP_PHY_SUBSLOT_TICKS)

/* A part of the channel's window: all of it, or (rule T3 a: its cell
 * runs) the next stretch its FT grants; nothing left: on at its end. */
static void search_part(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint64_t t = mac_earliest(mac, now, ONRP_PHY_OP_RX), e = pt->dwell_end;

	if (t >= e || !mac_pt_claim(mac, MAC_CLAIM_WIN, t, e, PART_MIN, &t, &e)) {
		pt->dwell_wait = true;
		pt->t_cb = ONRP_MAX(pt->dwell_end, now + 1U);
		return;
	}
	if (!pt->asked) {
		/* "Route for me" first — in a later part if this one is
		 * too short for it (T3 a). */
		uint64_t a = mac_pt_ask(mac, now, t, e);

		pt->asked = a != t || mac_pt_ask_lead(mac) == 0U;
		t = a;
	}

	int err = mac_pt_rx_open(mac, t, (uint32_t)(e - t));

	if (err != 0) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: search window refused (%d), again in 1 s", err);
		pt->t_cb = mac_now(mac) + RETRY_TICKS;
	}
}

static void search_listen(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint32_t frames = mac->par.cluster_period_frames;

	/* The network's beacon channel: until every parent's Network Beacon
	 * came by (5.1.5). */
	if (mac->cfg.beacon.network_channel != 0U &&
	    pt->chan[pt->ch_ix] == mac->cfg.beacon.network_channel) {
		frames = ONRP_MAX(frames, mac->par.network_period_frames);
	}

	uint32_t dwell = (frames + MAC_SEARCH_EXTRA_FRAMES) * ONRP_PHY_FRAME_TICKS;

	pt->asked = false;
	pt->dwell_wait = false;
	pt->dwell_end = mac_earliest(mac, now, ONRP_PHY_OP_RX) + mac_pt_ask_lead(mac) + dwell;
	search_part(mac, now);
}

/* The channel's window is over: the next channel, or the pass. */
static void search_done(struct onrp_mac *mac, uint64_t now);

static void channel_done(struct onrp_mac *mac, uint64_t now)
{
	if (++mac->pt->ch_ix < mac->pt->n_chan && !mac_pt_backups_done(mac)) {
		search_listen(mac, now);
		mac_pt_timer_arm(mac);
	} else {
		search_done(mac, now);
	}
}

/* A search pass now, or (at > now) after a pause (pt_lost.c). */
static void search_at(struct onrp_mac *mac, uint64_t now, uint64_t at)
{
	mac_pt_trust_left(mac); /* was it of the network? */
	mac_pt_look_stop(mac);
	mac_pt_assoc_lost(mac);
	/* dectRachResourceFailure was about the resources of the FT it leaves
	 * (5.3.3): left running, it expired at the first tick after the next
	 * sync — before that FT's RACH IE — and started a search again. */
	mac->pt->ra.fail_running = false;
	mac->par.mcs = mac->env->fixed.mcs; /* until it hears its FT (C2) */
	mac->state = ONRP_MAC_STATE_SEARCH;
	mac->pt->ch_ix = 0;
	mac->pt->n_cand = 0;
	mac->pt->t_cb = at > now ? at : 0;
	mac_pt_search_order(mac); /* a random first channel, its backups' first (N1) */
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
	struct onrp_mac_pt_state *pt = mac->pt;
	int ix = mac_pt_choose(mac);

	if (ix < 0) {
		if (mac_pt_waits(mac)) {
			/* for a router: the next short pass at once, not counted */
		} else if (pt->passes++ != 0) {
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
		/* The network that announces joining, from now on */
		(void)onrp_phy_network_id_set(mac->env->phy, pt->cand[ix].network_id);
	}
	/* It sends at its FT's MCS — the beacon's until the
	 * Association Response names the link's — at most its own highest. */
	mac->par.mcs = (uint8_t)ONRP_MIN(pt->cand[ix].mcs, mac->env->fixed.mcs);
	mac_pt_grid_take(mac, &pt->cand[ix]);
	mac_pt_cb_synced(mac, now);
}

void mac_pt_search_due(struct onrp_mac *mac, uint64_t now)
{
	if (mac->pt->dwell_wait) {
		mac->pt->dwell_wait = false;
		channel_done(mac, now); /* its cell had the rest of it (T3 a) */
	} else {
		search_listen(mac, now); /* a refused RX, or after a pause */
	}
}

void mac_pt_search_closed(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	mac->pt->cb_open = false;
	/* A window the radio did not run heard nothing: the same channel
	 * again later, not the end of a pass. */
	if (!mac_ran(evt->result) && evt->result != ONRP_PHY_ERR_CANCELED) {
		mac->stats.data.win_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: search window %s, again in 1 s",
			onrp_phy_result_str(evt->result));
		mac->pt->t_cb = evt->time + RETRY_TICKS;
		mac_pt_timer_arm(mac);
		return;
	}
	if (mac_pt_claims(mac) && evt->time + PART_MIN < mac->pt->dwell_end) {
		search_part(mac, evt->time); /* more of this channel (T3 a) */
		mac_pt_timer_arm(mac);
	} else {
		channel_done(mac, evt->time);
	}
}
