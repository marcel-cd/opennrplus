// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the FT of a router: its cell's plan around its PT's times
 * (rule T3; the clock and what is drawn: ft_follow.c).
 *
 *  - The first plan, once the PT has its slot (mac_ft_follow_begin()):
 *    frame 0 a Cluster Beacon frame where the Association Request named
 *    it (Time to next) — the parent keeps the slot out of those frames.
 *    Reserved for the PT (ft_resv.c): its slot and the parent's Cluster
 *    Beacon window. The Network Beacons and the door's frame phase go
 *    where no reservation is.
 *  - A new parent, or a new slot (mac_ft_follow_replan(), rule T3 b, c;
 *    4.5c): the cell keeps its frames and its timing — the new parent's
 *    grid lies at an offset, whole frames and part of one, from the
 *    cell's frame now; the reservations anew; the Network Beacons and the
 *    door moved if they meet them; every child whose slot meets them
 *    moved (ft_move.c), its old slot served until it took the new one.
 *  - What cannot be planned leaves the router a leaf (logged, counted),
 *    never a cell that collides: before its first beacon it stays one; a
 *    running cell lets its children go (ft_hold.c).
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

static int plan_fail(struct onrp_mac *mac, const char *what)
{
	mac->stats.plan_err++;
	mac_log(mac, ONRP_MAC_LOG_ERR, "router: %s meet the parent's slot, no cell (T3)", what);
	return -ENOSPC;
}

/* Its Network Beacons halfway between its Cluster Beacons from frame cb
 * (one of them) on, or a frame later; its door's frame phase from the
 * drawn one (N1) — both where no reservation is. */
static int beacons_door(struct onrp_mac *mac, uint32_t cb)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	uint32_t own_cp = mac->par.cluster_period_frames;
	uint32_t np = mac->par.network_period_frames;
	uint32_t e = mac->cfg.rach.every_frames;
	uint64_t beacon = (1ULL << ft->fm.beacon_len) - 1U;
	uint64_t door = mac_fmap_door_mask(&ft->fm);

	ft->next_nb = UINT32_MAX;
	for (uint32_t j = 0; j <= e && ft->next_nb == UINT32_MAX; j++) {
		uint32_t nb = cb + own_cp / 2U + j;

		if ((nb - cb) % own_cp != 0 && !mac_ft_resv_meets(mac, nb, np, beacon)) {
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
	return 0;
}

int mac_ft_follow_begin(struct onrp_mac *mac, uint64_t from)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	const struct onrp_mac *pt = ft->follow;
	uint32_t cp = mac_ft_parent_period(pt);
	uint32_t own_cp = mac->par.cluster_period_frames;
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
	ft->resv[2] = mac_ft_resv_win(mac); /* the parent's broadcast window (7.1b) */
	ft->resv[3] = mac_ft_resv_xfer(mac); /* its PT's transfer slot (7.1c) */

	uint64_t beacon = (1ULL << ft->fm.beacon_len) - 1U;

	if (mac_ft_resv_meets(mac, 0, own_cp, beacon)) {
		return plan_fail(mac, "its Cluster Beacons");
	}
	if (beacons_door(mac, 0) != 0) {
		return -ENOSPC;
	}
	ft->parent = pt->pt.ft.long_id;
	mac_ft_route_update(mac, mac_now(mac));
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

int mac_ft_follow_replan(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	const struct onrp_mac *pt = ft->follow;
	uint32_t e = mac->cfg.rach.every_frames;
	uint32_t n = mac_ft_frame_of(mac, now) + 1U;
	uint64_t tc = mac_ft_frame_time(mac, n), half = ONRP_PHY_FRAME_TICKS / 2U;
	uint32_t m = mac_pt_frame_of(pt, tc + half);
	uint64_t beacon = (1ULL << ft->fm.beacon_len) - 1U;

	/* Rule T3 b: the cell keeps its frames — the parent's frame nearest to
	 * ours lies delta before it (the PT counts its frames anew from its
	 * lock: off may be "negative", it is used modulo 2^32). */
	while (m > 0U && mac_pt_frame_start(pt, m) > tc + half) {
		m--;
	}
	ft->off = m - n;
	ft->delta = (int32_t)((int64_t)tc - (int64_t)mac_pt_frame_start(pt, m));
	ft->resv[0] = mac_ft_resv_slot(mac);
	ft->resv[1] = mac_ft_resv_beacon(mac, mac_ft_parent_period(pt));
	ft->resv[2] = mac_ft_resv_win(mac);
	ft->resv[3] = mac_ft_resv_xfer(mac);
	ft->parent = pt->pt.ft.long_id;
	if (mac_ft_resv_meets(mac, ft->next_cb, mac->par.cluster_period_frames, beacon) ||
	    beacons_door(mac, ft->next_cb) != 0) {
		(void)plan_fail(mac, "its new parent's times");
		mac_ft_let_go(mac, now); /* no cell around them (T3) */
		return -ENOSPC;
	}
	ft->next_door = n + (ft->door_phase + e - n % e) % e;
	/* Rule T3 c: a child whose slot meets them moves. */
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &ft->child[i];

		if (c->used && c->alloc.valid && !c->moving && mac_ft_resv_clash(mac, &c->alloc)) {
			(void)mac_ft_move(mac, c, "it meets the router's new slot (T3 c)");
		}
	}
	mac_ft_lms_recheck(mac); /* planned before: off the new plan (4.5c-2) */
	mac_ft_route_update(mac, now);
	mac_log(mac, ONRP_MAC_LOG_INF,
		"router: parent 0x%08x, cell kept: its frame + %u = parent frame, %d subslots on; "
		"its slot every %u frames from frame %u kept free, door phase %u",
		(unsigned int)ft->parent, (unsigned int)ft->off,
		(int)(ft->delta / (int32_t)ONRP_PHY_SUBSLOT_TICKS), (unsigned int)ft->resv[0].repeat,
		(unsigned int)ft->resv[0].first, (unsigned int)ft->door_phase);
	mac_ft_arm(mac);
	return 0;
}
