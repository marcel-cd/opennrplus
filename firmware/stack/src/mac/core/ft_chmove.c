// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: its cell changes the channel without a break (rule F1;
 * TS 103 636-4 5.1.2: an RD "should re-initiate the Operating Channel(s)
 * and Subslot(s) selection procedure when the number of busy subslots >=
 * CHANNEL_LOADED"; 6.4.2.3: Next Cluster Channel, Time to next).
 *
 *  - Why: a re-scan (scanStatusValid over, ft_work.c) found its channel
 *    loaded — 80 % of the measured subslots busy (CHANNEL_LOADED, 7.2) —
 *    and another one better; or the application asked for it
 *    (onrp_mac_ft_channel_move(): an operator, a test).
 *  - Where: the scan's choice among the channels no cell near it uses
 *    (ft_scan.c: its parent's, its routers', those its parent named).
 *  - Announced for mesh.channel_lead_s: every Cluster Beacon carries Next
 *    Cluster Channel and Time to next, the start of the first Cluster
 *    Beacon period on the new channel; until then its beacons go on here
 *    (impl.: the two fields name the next period a receiver has to be
 *    in). The children that sleep hear no beacons (rule T2): they get the
 *    same IE in the answers to their uplinks (6.4.2.3: an RD "may use a
 *    unicast transmission for transmitting a cluster beacon message to a
 *    specific RD"), the first MV_TOLD_FIRST before any DL data.
 *  - The change: every operation of frame mv_frame and later is on the
 *    new channel (mac_ft_carrier()), the last-minute scan from two frames
 *    before it; frames, slots, keys and the children's records stay. A
 *    child that missed every announcement loses the link and searches
 *    (H1).
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"
#include "mesh_priv.h"

#define CHANNEL_LOADED_PCT 80U /* CHANNEL_LOADED (7.2) */
#define MV_TOLD_FIRST      2U  /* answers naming the channel before DL data goes on */

uint16_t mac_ft_carrier(const struct onrp_mac *mac, uint32_t f)
{
	return mac->ft.mv_on && f >= mac->ft.mv_frame ? mac->ft.mv_carrier : mac->ft.carrier;
}

bool mac_ft_chmove_first(const struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	return mac->ft.mv_on && c->alloc.valid && c->d.mv_told < MV_TOLD_FIRST;
}

bool mac_ft_chan_loaded(const struct onrp_mac_chan *c)
{
	unsigned int n = (unsigned int)c->free + c->possible + c->busy;

	return n != 0U && (unsigned int)c->busy * 100U >= CHANNEL_LOADED_PCT * n;
}

bool mac_ft_chmove_ie(const struct onrp_mac *mac, uint32_t f, uint32_t off_us,
		      struct onrp_mac_cluster_beacon *cb)
{
	const struct onrp_mac_ft_state *ft = &mac->ft;

	if (!ft->mv_on || f >= ft->mv_frame) {
		return false;
	}
	cb->next_channel = true;
	cb->next_cluster_channel = ft->mv_carrier;
	/* From the start of the packet this goes in (Table 6.4.2.2-1);
	 * frames are 10 ms. */
	cb->time_to_next = true;
	cb->time_to_next_us = (ft->mv_frame - f) * 10000U - off_us;
	return true;
}

int mac_ft_chmove_start(struct onrp_mac *mac, uint16_t carrier, const char *why)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	uint32_t period = ONRP_MAX(mac->par.cluster_period_frames, 1U);
	uint32_t lead = (uint32_t)mac->cfg.mesh.channel_lead_s * 100U; /* frames */
	uint32_t at;

	if (mac->state != ONRP_MAC_STATE_BEACON || carrier == 0U ||
	    carrier > ONRP_MAC_CHANNEL_MAX) {
		return -EINVAL;
	}
	if (ft->mv_on) {
		return -EALREADY;
	}
	if (carrier == ft->carrier) {
		return 0;
	}
	/* The first Cluster Beacon after the lead. */
	at = ft->next_cb;
	while (at < mac_ft_frame_of(mac, mac_now(mac)) + lead) {
		at += period;
	}
	ft->mv_on = true;
	ft->mv_carrier = carrier;
	ft->mv_frame = at;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		ft->child[i].d.mv_told = 0;
	}
	mac_log(mac, ONRP_MAC_LOG_INF,
		"FT: its cell changes from channel %u to %u in %u s (frame %u): %s", ft->carrier,
		carrier, (unsigned int)mac->cfg.mesh.channel_lead_s, (unsigned int)at, why);
	return 0;
}

void mac_ft_chmove_tick(struct onrp_mac *mac, uint32_t f, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	uint16_t was = ft->carrier;

	/* A frame later: nothing of a frame before mv_frame is planned any
	 * more (an answer to the last door, say). */
	if (!ft->mv_on || f <= ft->mv_frame) {
		return;
	}
	ft->carrier = ft->mv_carrier;
	ft->mv_on = false;
	mac->stats.ch_moves++;

	const struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_CHANNEL,
		.channel = {.carrier = ft->carrier, .scanned = ft->scanned, .moved = true, .was = was},
	};

	/* The measurement that chose it counts (5.1.2 step 6). */
	ft->scan_valid_until = now + ONRP_PHY_MS_TO_TICKS(MAC_SCAN_STATUS_VALID_MS);
	mac_log(mac, ONRP_MAC_LOG_INF, "FT: its cell is on channel %u now (was %u)", ft->carrier,
		was);
	/* The answers waiting were made for the old one. */
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (ft->child[i].used) {
			mac_ft_resp_prepare(mac, &ft->child[i]);
		}
	}
	mac_indicate(mac, &ind);
}

void mac_ft_chmove_scanned(struct onrp_mac *mac, const struct onrp_mac_chan *best,
			   const struct onrp_mac_chan *cur)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	bool want = ft->mv_want;

	ft->mv_want = false;
	if (best == NULL || best->carrier == ft->carrier) {
		if (want) {
			mac_log(mac, ONRP_MAC_LOG_WRN, "FT: no other channel to change to");
		}
		return;
	}
	if (want) {
		(void)mac_ft_chmove_start(mac, best->carrier, "asked for");
	} else if (cur != NULL && mac_ft_chan_loaded(cur) && mac_chan_better(best, cur)) {
		(void)mac_ft_chmove_start(mac, best->carrier, "its channel is loaded (5.1.2)");
	} else if (cur == NULL || mac_chan_better(best, cur)) {
		mac_log(mac, ONRP_MAC_LOG_INF,
			"re-scan: channel %u now looks better than %u (staying: not loaded)",
			best->carrier, ft->carrier);
	}
}

int onrp_mac_ft_channel_move(struct onrp_mac *mac, uint16_t carrier)
{
	struct onrp_mac_ft_state *ft = &mac->ft;

	if (mac->role != ONRP_MAC_ROLE_FT || mac->state != ONRP_MAC_STATE_BEACON) {
		return -EINVAL;
	}
	if (ft->mv_on || ft->mv_want) {
		return -EALREADY;
	}
	if (carrier != 0U) {
		return mac_ft_chmove_start(mac, carrier, "asked for");
	}
	/* The scan chooses: now if none runs, else the running one. */
	ft->mv_want = true;
	if (!ft->rescan) {
		mac_ft_scan_start(mac, mac_now(mac), true);
	}
	return 0;
}
