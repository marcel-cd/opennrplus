// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
 *  - A new parent, or a new slot (mac_ft_follow_replan(), rule T3 b, c):
 *    the cell keeps its frames and its timing — the new parent's
 *    grid lies at an offset, whole frames and part of one, from the
 *    cell's frame now; the reservations anew; the Network Beacons and the
 *    door moved if they meet them, the door off the children's slots;
 *    every child whose slot meets them moved (ft_move.c), its old slot
 *    served until it took the new one.
 *  - What cannot be planned leaves the router a leaf (logged, counted),
 *    never a cell that collides: before its first beacon it stays one; a
 *    running cell lets its children go (ft_hold.c).
 *  - So a router does not move to a parent its cell cannot be planned
 *    around, while it has one (mac_ft_plan_fits(); impl.): seldom, when
 *    both send their Cluster Beacons at the same time (0.2 % of the
 *    phases), which the clock then keeps so.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

/* The plan is asked for before the move and made after it. Cells lie whole
 * subslots apart (rule N1), so a few ticks of clock error between the two
 * can round a reservation a subslot wider: it has to fit 10 us either
 * side of what was measured (impl.). */
#define PLAN_SLACK ((int32_t)ONRP_PHY_US_TO_TICKS(10U))

static bool in_door(const struct onrp_mac *mac, const struct onrp_mac_alloc *a, uint32_t d,
		    uint32_t e)
{
	return a->valid && mac_alloc_hits_door(&mac->ft->fm, a) && mac_alloc_meets(a, d, e);
}

/* A child's slot (the old one too of a child that moves) lies in the
 * door's subslots of frames ≡ d (mod e). */
static bool child_in_door(const struct onrp_mac *mac, uint32_t d, uint32_t e)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (c->used && (in_door(mac, &c->alloc, d, e) ||
				(c->moving && in_door(mac, &c->old, d, e)))) {
			return true;
		}
	}
	return false;
}

/* The door's frame phase: from the drawn one (N1) the first where no
 * reservation is — nor, while there is such a one, a child's slot: the
 * door would take all its occurrences, and it would not even hear of a
 * new one. UINT32_MAX: none. */
static uint32_t door_phase(const struct onrp_mac *mac)
{
	uint64_t door = mac_fmap_door_mask(&mac->ft->fm);
	uint32_t e = mac->cfg.rach.every_frames;
	uint32_t d0 = mac_ft_door_start(mac), any = UINT32_MAX;

	for (uint32_t j = 0; j < e; j++) {
		uint32_t d = (d0 + j) % e;

		if (mac_ft_resv_meets(mac, d, e, door)) {
			continue;
		}
		if (!child_in_door(mac, d, e)) {
			return d;
		}
		any = any == UINT32_MAX ? d : any;
	}
	return any;
}

/* The beacon area's subslots. */
static uint64_t beacon_mask(const struct onrp_mac *mac)
{
	return (1ULL << mac->ft->fm.beacon_len) - 1U;
}

/* Its Network Beacons halfway between its Cluster Beacons from frame cb
 * (one of them) on, or a frame later, where no reservation is.
 * UINT32_MAX: nowhere. */
static uint32_t nb_frame(const struct onrp_mac *mac, uint32_t cb)
{
	uint32_t own_cp = mac->par.cluster_period_frames;

	for (uint32_t j = 0; j <= mac->cfg.rach.every_frames; j++) {
		uint32_t nb = cb + own_cp / 2U + j;

		if ((nb - cb) % own_cp != 0 &&
		    !mac_ft_resv_meets(mac, nb, mac->par.network_period_frames, beacon_mask(mac))) {
			return nb;
		}
	}
	return UINT32_MAX;
}

/* The cell with its Cluster Beacons from frame cb on, around the
 * reservations: its Network Beacons' frame, its door's phase (NULL), or
 * what finds no place. */
static const char *no_place(const struct onrp_mac *mac, uint32_t cb, uint32_t *nb, uint32_t *door)
{
	if (mac_ft_resv_meets(mac, cb, mac->par.cluster_period_frames, beacon_mask(mac))) {
		return "its Cluster Beacons";
	}
	*nb = nb_frame(mac, cb);
	if (*nb == UINT32_MAX) {
		return "all Network Beacon frames";
	}
	*door = door_phase(mac);
	return *door == UINT32_MAX ? "all door frames" : NULL;
}

static int plan(struct onrp_mac *mac, uint32_t cb)
{
	const char *what = no_place(mac, cb, &mac->ft->next_nb, &mac->ft->door_phase);

	if (what == NULL) {
		return 0;
	}
	mac->stats.plan_err++;
	mac_log(mac, ONRP_MAC_LOG_ERR, "router: %s meet the parent's times, no cell (T3)", what);
	return -ENOSPC;
}

int mac_ft_follow_begin(struct onrp_mac *mac, uint64_t from)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	const struct onrp_mac *pt = ft->follow;
	uint32_t cp = mac_ft_parent_period(pt);
	uint32_t want = (pt->pt->cb_frame % cp + mac_ft_follow_phase(mac)) % cp;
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
		.ppb = pt->pt->drift_ppb};
	mac_fmap_build(mac, &ft->fm);
	ft->resv[0] = mac_ft_resv_slot(mac);
	ft->resv[1] = mac_ft_resv_beacon(mac, pt->pt->cb_frame, cp);
	ft->resv[2] = mac_ft_resv_win(mac); /* the parent's broadcast window */
	ft->resv[3] = mac_ft_resv_xfer(mac); /* its PT's transfer slot */

	if (plan(mac, 0) != 0) {
		return -ENOSPC;
	}
	ft->parent = pt->pt->ft.long_id;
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
	struct onrp_mac_ft_state *ft = mac->ft;
	const struct onrp_mac *pt = ft->follow;
	uint32_t e = mac->cfg.rach.every_frames;
	uint32_t n = mac_ft_frame_of(mac, now) + 1U;
	uint64_t tc = mac_ft_frame_time(mac, n), half = ONRP_PHY_FRAME_TICKS / 2U;
	uint32_t m = mac_pt_frame_of(pt, tc + half);

	/* Rule T3 b: the cell keeps its frames — the parent's frame nearest to
	 * ours lies delta before it (the PT counts its frames anew from its
	 * lock: off may be "negative", it is used modulo 2^32). */
	while (m > 0U && mac_pt_frame_start(pt, m) > tc + half) {
		m--;
	}
	ft->off = m - n;
	ft->delta = (int32_t)((int64_t)tc - (int64_t)mac_pt_frame_start(pt, m));
	ft->resv[0] = mac_ft_resv_slot(mac);
	ft->resv[1] = mac_ft_resv_beacon(mac, pt->pt->cb_frame, mac_ft_parent_period(pt));
	ft->resv[2] = mac_ft_resv_win(mac);
	ft->resv[3] = mac_ft_resv_xfer(mac);
	ft->parent = pt->pt->ft.long_id;
	if (plan(mac, ft->next_cb) != 0) {
		mac_ft_let_go(mac, now); /* no cell around them (T3) */
		return -ENOSPC;
	}
	ft->next_door = n + (ft->door_phase + e - n % e) % e;
	/* Rule T3 c: a child whose slot meets them moves. */
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &ft->child[i];

		if (c->used && c->alloc.valid && !c->moving &&
		    (mac_ft_resv_clash(mac, &c->alloc) ||
		     in_door(mac, &c->alloc, ft->door_phase, e))) {
			(void)mac_ft_move(mac, c, "it meets the router's new times (T3 c)");
		}
	}
	mac_ft_lms_recheck(mac); /* planned before: off the new plan */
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

bool mac_ft_plan_fits(struct onrp_mac *mac, const struct onrp_mac_ft_seen *t,
		      const struct onrp_mac_pt_answer *a)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	const struct onrp_mac_ft_resv slot = ft->resv[0], beacon = ft->resv[1];
	const uint32_t off = ft->off;
	const int32_t delta = ft->delta;
	uint32_t n = mac_ft_frame_of(mac, t->cb_stf + ONRP_PHY_FRAME_TICKS / 2U), nb, door;
	uint32_t f = a != NULL ? (uint32_t)((a->stf - t->cb_stf) / ONRP_PHY_FRAME_TICKS) : 0U;
	int32_t d = (int32_t)(int64_t)(mac_ft_frame_time(mac, n) - t->cb_stf);
	bool fits = true;

	/* Reserved as mac_ft_follow_replan() would, for this question only —
	 * its frames counted from the Cluster Beacon it was heard with
	 * (mac_pt_grid_take()) — and put back. */
	ft->off = 0U - n;
	for (int k = -1; k <= 1 && fits; k += 2) {
		ft->delta = d + k * PLAN_SLACK;
		ft->resv[0].valid = false;
		ft->resv[1] = mac_ft_resv_beacon(mac, 0U, mac_pt_period_of(mac, t));
		if (a != NULL) {
			ft->resv[0] = mac_ft_resv_offer(
				mac, &a->alloc,
				mac_pt_alloc_first(&a->alloc, f, (uint8_t)(t->sfn + f)));
		}
		fits = no_place(mac, ft->next_cb, &nb, &door) == NULL;
	}
	ft->off = off;
	ft->delta = delta;
	ft->resv[0] = slot;
	ft->resv[1] = beacon;
	return fits;
}
