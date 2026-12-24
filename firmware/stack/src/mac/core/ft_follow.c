// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the FT of a router (rule T3; doc/stack/mac.org,
 * "Mesh"): its cell planned around its PT's times, on a clock that
 * follows the parent's.
 *
 *  - The clock. Frame n of the cell starts near where the PT expects
 *    the parent's frame n + off, delta later. Every UPDATE_FRAMES, after a frame's
 *    work: the rate moves 1/RATE_GAIN of the way to the PT's drift
 *    estimate, the phase by at most STEP_MAX towards the PT's grid. The
 *    PT's estimate jumps after every T2 correction (by 1 ppm below a
 *    router, simulator); the cell must not: its children estimate
 *    their rate from it over 100 ms, where a step of 14 ticks already
 *    reads as 2 ppm, and what jumps in one cell jumps more in the next
 *    (simulator, 30 nodes: 17 µs at the third router, its child lost).
 *    The phase may wander: the slot's reservation has a subslot either
 *    side.
 *  - Drawn from the router's Long RD ID (rule N1, as Orchestra places a
 *    node's beacon slot by a hash of its address): the frame of its
 *    Cluster Beacons after its parent's, 2 .. period - 2
 *    (mac_ft_follow_phase()); the offset of its frames to its parent's,
 *    -24 .. 23 whole subslots (mac_ft_follow_delta()); its door's frame
 *    phase, the first free one from a drawn start. Before: a quarter
 *    period after the parent's, every frame on the parent's, the door at
 *    the first free phase — so every router of one level beaconed in the
 *    same frame, and two of them on one channel destroyed each other's
 *    beacons every period (simulator, a hall of 30).
 *  - The plan, made once the PT has its slot (mac_ft_follow_begin()).
 *    Frame 0 is a Cluster Beacon frame; where it is, the Association
 *    Request named as Time to next (6.4.2.4, mac_ft_follow_ttn_us()) — the
 *    parent keeps the slot out of those frames. Reserved for the PT, in
 *    the cell's subslots through the offset (ft_resv.c): its slot — UL,
 *    DL, the guard after them and one subslot for the two RX guards that
 *    meet there (the PT's DL window closes 50 µs late, the next block's
 *    opens 27 µs early), one subslot before it for the cell's phase — and
 *    the parent's Cluster Beacon window, one subslot either side.
 *    The Network Beacons and the door's frame phase go where no
 *    reservation is. What cannot be planned leaves the router a leaf
 *    (logged, counted), never a cell that collides.
 *  - Route Info IE (-4 6.4.3.2): the parent's sink, the PT's cost
 *    through its parent — the parent's + the link's, measured, + the
 *    node's own (mesh_cost.c, rule A1). Without a parent, or with one
 *    that has no route: 255, "no route", from the next beacon on (rule
 *    L1, 2); the cost before it is kept for rule L1, 3 (pt_select.c).
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define WAIT_TICKS        ONRP_PHY_MS_TO_TICKS(100)
#define UPDATE_FRAMES     10U /* the clock's update interval: 100 ms */
#define RATE_GAIN         8   /* the rate: 1/8 of the way per update */
#define STEP_MAX          2   /* the phase: at most 2 ticks (29 ns) per update */
#define SS                ONRP_PHY_SUBSLOTS_PER_FRAME
/* Independent draws from one Long RD ID (N1). */
#define SALT_PHASE        0x50484153U
#define SALT_DELTA        0x44454C54U
#define SALT_DOOR         0x444F4F52U

int onrp_mac_ft_follow(struct onrp_mac *ft, struct onrp_mac *pt)
{
	if (ft == NULL || pt == NULL || ft == pt || ft->env == NULL || pt->env == NULL ||
	    !MAC_FT(ft) || pt->role != ONRP_MAC_ROLE_PT || ft->running) {
		return -EINVAL;
	}
	ft->ft->follow = pt;
	pt->router_ft = ft;
	return 0;
}

/* The PT is associated as a router, has a slot and a grid with a rate. */
bool mac_ft_follow_ready(const struct onrp_mac *mac)
{
	const struct onrp_mac *pt = mac->ft->follow;

	/* Its association says FT Mode: the parent placed the slot around
	 * the cell's beacons (Time to next, T3). */
	return pt != NULL && pt->running && pt->state == ONRP_MAC_STATE_SYNCED &&
	       pt->pt->as.state == ONRP_MAC_ASSOC_DONE && pt->pt->as.ft_mode &&
	       pt->pt->as.mode_change == MAC_MODE_NONE && pt->pt->as.alloc.valid &&
	       (pt->pt->drift_valid || pt->pt->d.t2_valid);
}

uint64_t mac_ft_follow_wait(void)
{
	return WAIT_TICKS;
}

uint32_t mac_ft_parent_period(const struct onrp_mac *pt)
{
	return pt->pt->period != 0 ? pt->pt->period : pt->par.cluster_period_frames;
}

uint32_t mac_ft_follow_phase(const struct onrp_mac *mac)
{
	uint32_t cp = mac->ft->follow != NULL ? mac_ft_parent_period(mac->ft->follow) : 0U;

	/* Not on the parent's beacon frame nor next to it (its window and
	 * the last-minute scan before ours). */
	return cp > 4U ? 2U + mac_alloc_hash(mac->long_id ^ SALT_PHASE) % (cp - 3U) : cp / 2U;
}

int32_t mac_ft_follow_delta(const struct onrp_mac *mac)
{
	int32_t ss = (int32_t)(mac_alloc_hash(mac->long_id ^ SALT_DELTA) % SS) - (int32_t)SS / 2;

	return ss * (int32_t)ONRP_PHY_SUBSLOT_TICKS;
}

uint32_t mac_ft_door_start(const struct onrp_mac *mac)
{
	uint32_t e = mac->cfg.rach.every_frames != 0 ? mac->cfg.rach.every_frames : 1U;

	return mac_alloc_hash(mac->long_id ^ SALT_DOOR) % e;
}

uint32_t mac_ft_follow_ttn_us(const struct onrp_mac *mac)
{
	const struct onrp_mac *pt = mac->ft->follow;

	if (mac->state == ONRP_MAC_STATE_BEACON && pt != NULL) {
		/* Its cell runs (a new parent, or one it tries): its next
		 * Cluster Beacon as it is, from that one's last (the same
		 * period both). */
		uint64_t period = (uint64_t)mac_ft_parent_period(pt) * ONRP_PHY_FRAME_TICKS;
		uint64_t tp = mac_pt_ra_cb(pt);
		uint64_t tc = mac_ft_frame_time(mac, mac->ft->next_cb);

		while (tc < tp) {
			tc += (uint64_t)mac->par.cluster_period_frames * ONRP_PHY_FRAME_TICKS;
		}
		return (uint32_t)((tc - tp) % period * 1000U / ONRP_PHY_TICKS_PER_MS);
	}
	int64_t us = (int64_t)mac_ft_follow_phase(mac) * 10000 +
		     (int64_t)mac_ft_follow_delta(mac) * 1000 / (int64_t)ONRP_PHY_TICKS_PER_MS;

	return (uint32_t)us; /* phase >= 2 frames, |delta| < half a frame */
}

/* ---- The plan, the clock -------------------------------------------------------- */

void mac_ft_route_update(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;

	if (ft->letgo_at != 0) {
		return; /* letting go is for good: "no route" until it stops */
	}
	const struct onrp_mac *pt = ft->follow;

	if (pt->pt->look.moving) {
		return; /* its own move: the last cost meanwhile */
	}
	bool up = pt->state == ONRP_MAC_STATE_SYNCED && pt->pt->as.state == ONRP_MAC_ASSOC_DONE;
	uint16_t cost = up ? mac_pt_cost_through(pt, &pt->pt->ft, true) : ONRP_MAC_ROUTE_COST_NONE;

	if (cost < ONRP_MAC_ROUTE_COST_NO) {
		ft->route_sink = pt->pt->ft.route_sink;
		ft->route_cost = (uint8_t)cost;
		ft->noroute_at = 0;
		return;
	}
	if (ft->noroute_at == 0) {
		ft->noroute_at = now != 0 ? now : 1U;
		ft->last_cost = ft->route_cost;
		ft->route_cost = ONRP_MAC_ROUTE_COST_NO;
		mac_log(mac, ONRP_MAC_LOG_INF, "router: no route (was cost %u)", ft->last_cost);
	}
}

void mac_ft_follow_prepare(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	const struct onrp_mac *pt = ft->follow;

	ft->resv[0] = ft->resv[1] = ft->resv[2] = ft->resv[3] = (struct onrp_mac_ft_resv){0};
	if (pt == NULL || pt->state != ONRP_MAC_STATE_SYNCED ||
	    pt->pt->as.state != ONRP_MAC_ASSOC_DONE) {
		return;
	}
	/* The scan's frames on the parent's grid, the PT's times kept free
	 * (T3); the plan makes them anew (mac_ft_follow_begin()). */
	ft->off = mac_pt_frame_of(pt, now);
	ft->delta = mac_ft_follow_delta(mac);
	ft->anc = (struct onrp_mac_ft_anchor){
		.frame = 0, .t = mac_pt_frame_start(pt, ft->off) + (uint64_t)(int64_t)ft->delta,
		.ppb = pt->pt->drift_ppb};
	mac_fmap_build(mac, &ft->fm);
	ft->resv[0] = mac_ft_resv_slot(mac);
	ft->resv[1] = mac_ft_resv_beacon(mac, pt->pt->cb_frame, mac_ft_parent_period(pt));
}

void mac_ft_follow_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	const struct onrp_mac *pt = ft->follow;

	if (pt == NULL) {
		return;
	}

	/* Rule T3: without a parent (or before its slot) no reservation — its
	 * PT claims time (a); a new parent or a new slot: the plan anew, the
	 * cell kept (b, c). */
	if (pt->state != ONRP_MAC_STATE_SYNCED || pt->pt->as.state != ONRP_MAC_ASSOC_DONE ||
	    !pt->pt->as.ft_mode || pt->pt->as.mode_change != MAC_MODE_NONE) {
		ft->resv[0].valid = false;
		ft->resv[1].valid = false;
	} else {
		struct onrp_mac_ft_resv s = mac_ft_resv_slot(mac);

		if (!ft->resv[0].valid || ft->parent != pt->pt->ft.long_id || !s.valid ||
		    s.first != ft->resv[0].first || s.lo != ft->resv[0].lo ||
		    s.repeat != ft->resv[0].repeat) {
			(void)mac_ft_follow_replan(mac, now);
		}
	}
	mac_ft_route_update(mac, now);

	uint32_t n = mac_ft_frame_of(mac, now) + 1U;

	if (n < ft->anc.frame + UPDATE_FRAMES) {
		return;
	}

	uint64_t have = mac_ft_frame_time(mac, n);
	int64_t ppb = ft->anc.ppb;
	int64_t step = 0;

	/* Without the parent's grid: on at the last rate, re-anchored all
	 * the same — the radio's HARQ grid counts plain subslots from the
	 * anchor, and at 7 ppm it is a subslot boundary off after 5 s: a
	 * child's uplink ending there was answered a subslot late, its slot
	 * then failed (simulator, gateway restart). So too with a new parent
	 * until the cell is planned for its grid and its rate is known: pulled
	 * to a rate of 0 meanwhile, the cell came 26 us off what its children
	 * count, and they lost it (simulator, clocks 10 ppm apart). */
	if (pt->state == ONRP_MAC_STATE_SYNCED && ft->resv[0].valid && pt->pt->drift_valid) {
		step = ONRP_CLAMP((int64_t)(mac_pt_frame_start(pt, n + ft->off) +
					    (uint64_t)(int64_t)ft->delta - have) / 16,
				  -STEP_MAX, STEP_MAX);
		ppb += ((int64_t)pt->pt->drift_ppb - ppb) / RATE_GAIN;
	}
	ft->anc = (struct onrp_mac_ft_anchor){
		.frame = n, .t = have + (uint64_t)step, .ppb = (int32_t)ppb};
	(void)onrp_phy_harq_timing_set(mac->env->phy, ft->anc.t,
				       onrp_phy_caps(mac->env->phy)->harq_delay);
}
