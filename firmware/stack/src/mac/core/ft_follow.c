// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the FT of a router (plan 4.5, rule T3; doc/stack/mac.md,
 * "Mesh"): its cell planned around its PT's times, on a clock that
 * follows the parent's.
 *
 *  - The clock. Frame n of the cell starts near where the PT expects
 *    the parent's frame n + off, delta later. Every UPDATE_FRAMES, after a frame's
 *    work: the rate moves 1/RATE_GAIN of the way to the PT's drift
 *    estimate, the phase by at most STEP_MAX towards the PT's grid. The
 *    PT's estimate jumps after every T2 correction (by 1 ppm below a
 *    router, simulator 4.5a); the cell must not: its children estimate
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
	    ft->role != ONRP_MAC_ROLE_FT || pt->role != ONRP_MAC_ROLE_PT || ft->running) {
		return -EINVAL;
	}
	ft->ft.follow = pt;
	pt->router_ft = ft;
	return 0;
}

/* The PT is associated as a router, has a slot and a grid with a rate. */
bool mac_ft_follow_ready(const struct onrp_mac *mac)
{
	const struct onrp_mac *pt = mac->ft.follow;

	/* Its association says FT Mode: the parent placed the slot around
	 * the cell's beacons (Time to next, T3). */
	return pt != NULL && pt->running && pt->state == ONRP_MAC_STATE_SYNCED &&
	       pt->pt.as.state == ONRP_MAC_ASSOC_DONE && pt->pt.as.ft_mode &&
	       pt->pt.as.mode_change == MAC_MODE_NONE && pt->pt.as.alloc.valid &&
	       (pt->pt.drift_valid || pt->pt.d.t2_valid);
}

uint64_t mac_ft_follow_wait(void)
{
	return WAIT_TICKS;
}

static uint32_t parent_period(const struct onrp_mac *pt)
{
	return pt->pt.period != 0 ? pt->pt.period : pt->par.cluster_period_frames;
}

uint32_t mac_ft_follow_phase(const struct onrp_mac *mac)
{
	uint32_t cp = mac->ft.follow != NULL ? parent_period(mac->ft.follow) : 0U;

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
	int64_t us = (int64_t)mac_ft_follow_phase(mac) * 10000 +
		     (int64_t)mac_ft_follow_delta(mac) * 1000 / (int64_t)ONRP_PHY_TICKS_PER_MS;

	return (uint32_t)us; /* phase >= 2 frames, |delta| < half a frame */
}

/* ---- The plan, the clock -------------------------------------------------------- */

static void route_update(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	const struct onrp_mac *pt = ft->follow;
	bool up = pt->state == ONRP_MAC_STATE_SYNCED && pt->pt.as.state == ONRP_MAC_ASSOC_DONE;
	uint16_t cost = up ? mac_pt_cost_through(pt, &pt->pt.ft, true) : ONRP_MAC_ROUTE_COST_NONE;

	if (cost < ONRP_MAC_ROUTE_COST_NO) {
		ft->route_sink = pt->pt.ft.route_sink;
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

static int plan_fail(struct onrp_mac *mac, const char *what)
{
	mac->stats.plan_err++;
	mac_log(mac, ONRP_MAC_LOG_ERR, "router: %s meet the parent's slot, no cell (T3)", what);
	return -ENOSPC;
}

void mac_ft_follow_prepare(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	const struct onrp_mac *pt = ft->follow;

	ft->resv[0] = ft->resv[1] = (struct onrp_mac_ft_resv){0};
	if (pt == NULL || pt->state != ONRP_MAC_STATE_SYNCED ||
	    pt->pt.as.state != ONRP_MAC_ASSOC_DONE) {
		return;
	}
	/* The scan's frames on the parent's grid, the PT's times kept free
	 * (T3); the plan makes them anew (mac_ft_follow_begin()). */
	ft->off = mac_pt_frame_of(pt, now);
	ft->delta = mac_ft_follow_delta(mac);
	ft->anc = (struct onrp_mac_ft_anchor){
		.frame = 0, .t = mac_pt_frame_start(pt, ft->off) + (uint64_t)(int64_t)ft->delta,
		.ppb = pt->pt.drift_ppb};
	mac_fmap_build(mac, &ft->fm);
	ft->resv[0] = mac_ft_resv_slot(mac);
	ft->resv[1] = mac_ft_resv_beacon(mac, parent_period(pt));
}

int mac_ft_follow_begin(struct onrp_mac *mac, uint64_t from)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	const struct onrp_mac *pt = ft->follow;
	uint32_t cp = parent_period(pt);
	uint32_t own_cp = mac->par.cluster_period_frames;
	uint32_t np = mac->par.network_period_frames;
	uint32_t e = mac->cfg.rach.every_frames;
	uint32_t want = (pt->pt.cb_frame % cp + mac_ft_follow_phase(mac)) % cp;
	uint32_t f;

	/* Room before frame 0 for the first last-minute scan, in a frame the
	 * PT does not use (mac_ft_follow_pre_lms()). */
	from += (uint64_t)MAC_LMS_SEARCH * ONRP_PHY_FRAME_TICKS;
	f = mac_pt_frame_of(pt, from) + 1U; /* delta may be half a frame early */

	while (mac_pt_frame_start(pt, f) < from + ONRP_PHY_FRAME_TICKS / 2U) {
		f++;
	}
	ft->off = f + (want + cp - f % cp) % cp;
	ft->delta = mac_ft_follow_delta(mac);
	ft->anc = (struct onrp_mac_ft_anchor){
		.frame = 0, .t = mac_pt_frame_start(pt, ft->off) + (uint64_t)(int64_t)ft->delta,
		.ppb = pt->pt.drift_ppb};
	mac_fmap_build(mac, &ft->fm);
	ft->resv[0] = mac_ft_resv_slot(mac);
	ft->resv[1] = mac_ft_resv_beacon(mac, cp);

	uint64_t beacon = (1ULL << ft->fm.beacon_len) - 1U;
	uint64_t door = mac_fmap_door_mask(&ft->fm);

	if (mac_ft_resv_meets(mac, 0, own_cp, beacon)) {
		return plan_fail(mac, "its Cluster Beacons");
	}
	/* Network Beacons halfway between the Cluster Beacons, or a frame on. */
	ft->next_nb = UINT32_MAX;
	for (uint32_t j = 0; j <= e && ft->next_nb == UINT32_MAX; j++) {
		uint32_t nb = own_cp / 2U + j;

		if (nb % own_cp != 0 && !mac_ft_resv_meets(mac, nb, np, beacon)) {
			ft->next_nb = nb;
		}
	}
	if (ft->next_nb == UINT32_MAX) {
		return plan_fail(mac, "all Network Beacon frames");
	}
	ft->door_phase = UINT32_MAX;
	for (uint32_t j = 0, d0 = mac_ft_door_start(mac); j < e && ft->door_phase == UINT32_MAX;
	     j++) {
		uint32_t d = (d0 + j) % e; /* N1 */

		ft->door_phase = mac_ft_resv_meets(mac, d, e, door) ? UINT32_MAX : d;
	}
	if (ft->door_phase == UINT32_MAX) {
		return plan_fail(mac, "all door frames");
	}
	route_update(mac, mac_now(mac));
	mac_log(mac, ONRP_MAC_LOG_INF,
		"router: frame 0 = parent frame %u + %d subslots, beacons %u frames after the "
		"parent's; its slot every %u frames from frame %u kept free; Network Beacons from "
		"frame %u, door phase %u",
		(unsigned int)ft->off, (int)(ft->delta / (int32_t)ONRP_PHY_SUBSLOT_TICKS),
		(unsigned int)mac_ft_follow_phase(mac),
		(unsigned int)ft->resv[0].repeat, (unsigned int)ft->resv[0].first,
		(unsigned int)ft->next_nb, (unsigned int)ft->door_phase);
	return 0;
}

void mac_ft_follow_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	const struct onrp_mac *pt = ft->follow;

	if (pt == NULL) {
		return;
	}

	/* A new slot invalidates the plan: 4.5c makes it again. */
	struct onrp_mac_ft_resv s = mac_ft_resv_slot(mac);

	if (ft->resv[0].valid && (s.valid != ft->resv[0].valid || s.first != ft->resv[0].first ||
				  s.lo != ft->resv[0].lo || s.repeat != ft->resv[0].repeat)) {
		ft->resv[0].valid = false;
		mac->stats.plan_err++;
		mac_log(mac, ONRP_MAC_LOG_ERR, "router: the parent's slot changed, plan void");
	}
	route_update(mac, now);
	if (pt->state != ONRP_MAC_STATE_SYNCED) {
		return; /* on at the last rate */
	}

	uint32_t n = mac_ft_frame_of(mac, now) + 1U;

	if (n < ft->anc.frame + UPDATE_FRAMES) {
		return;
	}

	uint64_t have = mac_ft_frame_time(mac, n);
	int64_t err = (int64_t)(mac_pt_frame_start(pt, n + ft->off) + (uint64_t)(int64_t)ft->delta -
				have);
	int64_t ppb = ft->anc.ppb;

	ft->anc = (struct onrp_mac_ft_anchor){
		.frame = n,
		.t = have + (uint64_t)ONRP_CLAMP(err / 16, -STEP_MAX, STEP_MAX),
		.ppb = (int32_t)(ppb + ((int64_t)pt->pt.drift_ppb - ppb) / RATE_GAIN),
	};
	(void)onrp_phy_harq_timing_set(mac->env->phy, ft->anc.t,
				       onrp_phy_caps(mac->env->phy)->harq_delay);
}
