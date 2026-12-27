// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the PT of a router: the move to a better parent (TS 103
 * 636-4 5.7; doc/stack/mesh.org section 7). The new one first, the old
 * one after: 5.7 allows completing the new association before the
 * release, and a beacon proves nothing — a stranger's FT with our Network
 * ID and route cost 0 is the cheapest there is.
 *
 *  - The try: Association Requests (setup cause "mobility", 6.4.2.4) by
 *    random access to the FT it measured, beside the association, as a
 *    change of operating mode does (pt_route.c). Its link, its queue, its
 *    cell go on; the request and its answer window go in time the cell
 *    leaves (rule T3 a), an occurrence of its slot or of the cell's door
 *    there is skipped (pt_ra_plan.c, ft_claim.c). The other FT's door,
 *    Beacon Nonce and grid are those of the beacon it just heard
 *    (pt_ra_ft.c): nothing more is received of it. MAC_MOVE_REQUESTS
 *    requests, MAC_MOVE_TRY_MS in all (impl.) — a door that never fits its
 *    cell's times ends by the time.
 *  - The link counter of the requests is their own (rule S1): random at
 *    the first to this FT, going on at the next try of it, and the new
 *    link's once it took the node — never two at once towards one FT.
 *  - Accepted, by a response with a valid seal and our Association Nonce
 *    (5.8.5), with a slot its cell can be planned around (ft_plan.c): the
 *    answer is kept, the old parent gets its Association Release, cause
 *    "mobility", in its slot's next occurrence — or never
 *    (MAC_MOVE_RELEASE_MS; it forgets a silent child by itself) — then
 *    the new one is taken as after a search. Its cell keeps its frames
 *    (T3 b, c) and its cost meanwhile (ft_follow.c).
 *  - Not accepted: it stays as it was. No further move for
 *    mesh.move_after_s, twice as long after each one more that failed, a
 *    day at most, whichever FT it would be (impl.: a stranger invents
 *    IDs); one that works starts it anew. That FT ranks behind the others
 *    for twice that time (pt_trust.c), so a real better one is measured
 *    before it. Both are ours (impl.). If it did take the
 *    node and only its answers were lost, it holds it as a child until it
 *    forgets it: the node registers with the sink again, so its downlinks
 *    keep coming through its parent (net_route.c).
 *  - An FT where another child has its Short RD ID refuses it for good
 *    (5.8.5): the node keeps the ID, which its parent and its children
 *    use, and does not move there (impl.; associating anew it takes
 *    another, pt_resp.c).
 */

#include <errno.h>

#include <onrp/mac/codes.h>
#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

/* mesh.move_after_s, at least 60 s, is a day after this many doublings. */
#define FAILS_MAX 11U

bool mac_pt_beside(const struct onrp_mac *mac)
{
	return mac->pt->look.trying || mac->pt->as.mode_change != MAC_MODE_NONE;
}

bool mac_pt_try_meets(const struct onrp_mac *mac, uint64_t lo, uint64_t hi)
{
	const struct onrp_mac_pt_ra *ra = &mac->pt->ra;
	uint64_t gap = mac_radio_gap(mac) + (uint64_t)ONRP_PHY_SUBSLOT_TICKS;

	if (!mac->pt->look.trying || ra->job == MAC_RA_NONE || ra->need_plan) {
		return false;
	}
	return hi + gap > ra->tx_time - MAC_STF_GI_TICKS &&
	       lo < mac_pt_ra_window_open(mac, ra->tx_frame, ra->tx_time) +
			    mac_pt_ra_window_len(mac) + gap;
}

struct onrp_sec_tx_ctr *mac_pt_try_tx(struct onrp_mac *mac)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	/* A counter for each parent it tries (5.9.1.1: a random start); one
	 * at its end belongs to no link yet: a new one (sec.h). */
	if (lk->tx_peer != lk->tgt.long_id || onrp_sec_tx_spent(&lk->tx)) {
		onrp_sec_tx_init(&lk->tx, mac->env->random(mac->env->ctx),
				 (uint16_t)mac->env->random(mac->env->ctx));
		lk->tx_peer = lk->tgt.long_id;
	}
	return &lk->tx;
}

void mac_pt_try_start(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	lk->trying = true;
	lk->asked = 0;
	/* One and a half Cluster Beacon periods: the FT still accepts the
	 * Beacon Nonce in hand (its last ONRP_MAC_NONCES). */
	lk->wake = now + ONRP_PHY_MS_TO_TICKS(ONRP_MIN(MAC_MOVE_TRY_MS,
						       15U * mac->par.cluster_period_frames));
	ra->rach_ok = true;
	ra->rach = lk->tgt.rach;
	ra->rach_frame = 0;
	ra->rach_sfn = lk->tgt.sfn;
	ra->has_nonce = true;
	ra->nonce = lk->tgt.nonce;
	ra->cur_frame = 0;
	ra->cur_pos = 0;
	ra->cw_set = false;
	ra->fail_running = false;
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: asks 0x%08x beside its association with 0x%08x (5.7)",
		(unsigned int)lk->tgt.long_id, (unsigned int)mac->pt->ft.long_id);
	mac_pt_assoc_start(mac, now);
}

void mac_pt_try_stop(struct onrp_mac *mac)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	if (!lk->trying) {
		return;
	}
	mac_pt_ra_stop(mac);
	/* The door and the nonce were the other FT's; its parent's come with
	 * the next beacon (a router follows them all). */
	ra->rach_ok = false;
	ra->has_nonce = false;
	ra->cw_set = false;
	ra->fail_running = false;
	ra->cur_frame = 0;
	ra->cur_pos = 0;
	lk->trying = false;
	lk->tgt.long_id = 0;
	lk->wake = 0; /* the next look is planned at the next tick */
}

/* The move did not come off: it stays with its parent. */
static void failed(struct onrp_mac *mac, const char *why, bool doubt, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;
	uint32_t s = ONRP_MIN((uint32_t)mac->cfg.mesh.move_after_s << lk->fails,
			      MAC_MOVE_PAUSE_MAX_S);

	lk->fails += lk->fails < FAILS_MAX;
	lk->not_before = now + ONRP_PHY_MS_TO_TICKS((uint64_t)s * 1000U);
	mac->stats.moves_failed++;
	mac_log(mac, ONRP_MAC_LOG_WRN, "PT: 0x%08x %s: stays with 0x%08x, no move for %u s (5.7)",
		(unsigned int)lk->tgt.long_id, why, (unsigned int)mac->pt->ft.long_id,
		(unsigned int)s);
	if (doubt) {
		mac_pt_trust_doubt(mac, lk->tgt.long_id, 2U * s);
	}
	mac_pt_try_stop(mac);
	mac->pt->sr_new = true; /* its parent is still its parent (D1) */
	mac_pt_sr_tick(mac, now);
}

void mac_pt_try_noresp(struct onrp_mac *mac, uint64_t now)
{
	if (++mac->pt->look.asked < MAC_MOVE_REQUESTS) {
		mac_pt_assoc_start(mac, now);
	} else {
		failed(mac, "gave no valid answer", true, now);
	}
}

/* Its old parent has the release, or will not get it. */
static void over(struct onrp_mac *mac, uint64_t now)
{
	mac_pt_assoc_drop(mac, ONRP_MAC_ASSOC_RELEASED, ONRP_MAC_RELEASE_MOBILITY, false);
	mac_pt_try_released(mac, now);
}

/* It took the node: its answer is kept, the old parent released. */
static void took(struct onrp_mac *mac, const struct onrp_mac_pt_answer *a, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	lk->ans = *a;
	lk->trying = false;
	lk->moving = true;
	mac->pt->t_cb = 0; /* no more beacons of its old parent */
	mac->pt->expect = 0;
	lk->wake = now + ONRP_PHY_MS_TO_TICKS(MAC_MOVE_RELEASE_MS);
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: moves from 0x%08x to 0x%08x (cost %u through it) (5.7)",
		(unsigned int)mac->pt->ft.long_id, (unsigned int)lk->tgt.long_id,
		mac_pt_cost_through(mac, &lk->tgt, false));
	if (mac_pt_data_release(mac, ONRP_MAC_RELEASE_MOBILITY)) {
		mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_RELEASING);
	} else {
		over(mac, now);
	}
}

void mac_pt_try_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;
	uint64_t now = mac_now(mac);
	struct onrp_mac_pt_answer a;
	struct mac_updu u;
	int err = mac_updu_open(mac, rx->data, rx->len, &u);

	/* What is not its answer leaves the request unanswered (its window
	 * ends): no valid seal, or an old answer (5.8.5: discarded). */
	if (err != 0 || !u.has_resp || u.hdr.tx_addr != lk->tgt.long_id) {
		mac->stats.sec_err += err == -EBADMSG || err == -EACCES;
		return;
	}
	if (u.secured && (!u.has_token || u.token != mac->pt->ra.req_hpc)) {
		mac->stats.sec_err++;
		return;
	}
	mac->stats.rx++;
	mac_pt_ra_answered(mac);
	a = mac_pt_answer(&u, rx);
	if (u.resp.accepted && a.has_alloc && mac_pt_alloc_usable(&a.alloc) &&
	    mac_ft_plan_fits(MAC_CELL(mac), &lk->tgt, &a)) {
		took(mac, &a, now);
	} else if (u.resp.accepted) {
		/* A router needs a slot, and its cell with it (rule T3). */
		failed(mac, "gave no slot it can use", true, now);
	} else {
		int32_t secs = 0;

		/* 5.8.5: no request to it until its rejectTime is over. */
		(void)onrp_mac_code_value(ONRP_MAC_CODE_REJECT_TIMER_S, u.resp.reject_timer, &secs);
		mac->pt->as.hold_ft = lk->tgt.long_id;
		mac->pt->as.hold_until = now + ONRP_PHY_MS_TO_TICKS((uint64_t)secs * 1000U);
		mac->stats.assoc_rej++;
		failed(mac, "refused", u.resp.reject_cause == ONRP_MAC_REJECT_SHORT_ID_CONFLICT,
		       now);
	}
}

void mac_pt_try_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	if (!mac_due(mac, lk->wake, now)) {
		return;
	}
	if (lk->moving) {
		over(mac, now);
	} else if (mac->pt->ra.on_air || mac->pt->ra.rx_open) {
		lk->wake = now + ONRP_PHY_FRAME_TICKS; /* the last answer may still come */
	} else {
		failed(mac, lk->asked != 0 ? "gave no valid answer" : "could not be asked", true, now);
	}
}

void mac_pt_try_released(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	struct onrp_mac_pt_look *lk = &pt->look;

	if (!lk->moving) {
		return;
	}
	if (pt->cb_open) {
		/* Its old parent's beacon window (CB_M 0): not the new one's. */
		(void)onrp_phy_cancel(mac->env->phy, MAC_HANDLE(mac, MAC_H_PT_RX, pt->rx_seq));
		pt->rx_seq = (pt->rx_seq + 1U) & (MAC_WIN_SEQ - 1U);
		pt->cb_open = false;
	}
	pt->t_cb = 0;
	pt->mv_on = false; /* its old parent's channel change (F1) */
	pt->ra.cw_set = false;
	/* As after a search that chose it (pt_search.c), and its answer. */
	mac->par.mcs = (uint8_t)ONRP_MIN(lk->tgt.mcs, mac->env->fixed.mcs);
	mac_pt_grid_take(mac, &lk->tgt);
	pt->drift_ppb = lk->drift_ppb; /* its rate, over several beacons */
	pt->drift_valid = true;
	pt->as.tx = lk->tx; /* the link's from its first request on (S1) */
	pt->as.tx_ready = true;
	pt->as.tx_peer = lk->tx_peer;
	lk->tx_peer = 0;
	lk->moving = false;
	lk->tgt.long_id = 0;
	lk->wake = 0;
	lk->fails = 0;
	lk->not_before = 0;
	mac->stats.moves++;
	mac_pt_assoc_accepted(mac, &lk->ans, now);
	mac_pt_cb_synced(mac, now);
}
