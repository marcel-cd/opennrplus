// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the PT of a router: what a look found, and the move (plan
 * 4.5c-2; TS 103 636-4 5.7; doc/stack/mesh.org sections 6 and 7).
 *
 *  - Cheaper: the cost through the best FT heard (mesh_cost.c: its cost,
 *    the link estimated from its beacon, its own; rule L1: not its own
 *    child, not "no route") against the cost through its parent (the
 *    link measured). Lower by more than mesh.move_gain: measured at
 *    once; lower at all: noted, and measured once it was so on every
 *    look for mesh.move_after_s (RPL-lite's rule). An unmeasured link
 *    counts as 2 transmissions, so two equal parents never trade places.
 *  - Measured (5.7): a window at each of its next Cluster Beacons; heard
 *    and still so countToTrigger times in a row (the look's counts): it
 *    moves. Once not, or not heard: reset (5.7), dropped until a look
 *    finds it again. 5.7 counts beacons heard RELATIVE_QUALITY above the
 *    parent's; in a mesh the shorter path counts, not the stronger
 *    signal (rule A1) — the count is kept (impl.).
 *  - The move: Association Release to its parent, cause "mobility"
 *    (-4 6.4.2.6), in its next occurrence; then the new one as after a
 *    search (setup cause "mobility", 6.4.2.4). 5.7 allows associating
 *    first; one association at a time is simpler, the gap a few
 *    seconds. Its cell keeps its frames (T3 b, c) and its last cost
 *    meanwhile (ft_follow.c; the user 2026-12-04: "no route" would send
 *    the routers below it away for nothing). A move that fails —
 *    refused, beacons lost, random access failed — is a loss (section
 *    5): a search, its old parent's channel first (mac_pt_look_stop()).
 *  - Backups: the cheapest two FTs its looks heard, kept fresh.
 */

#include <onrp/mac/codes.h>
#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define PPM_MAX MAC_CLOCK_PPM_MAX

static uint16_t cost_now(const struct onrp_mac *mac)
{
	return mac_pt_cost_through(mac, &mac->pt.ft, mac->pt.link_q != 0);
}

static bool usable(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *c)
{
	return c->has_cb && c->long_id != mac->pt.ft.long_id && !mac_pt_ft_weak(c) &&
	       mac_pt_allowed(mac, c);
}

/* The cheapest two of its backups and this look's FTs (section 6). */
static void backups_merge(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = &mac->pt;

	for (int i = 0; i < pt->n_cand; i++) {
		const struct onrp_mac_ft_seen *c = &pt->cand[i];
		uint16_t via = mac_pt_cost_through(mac, c, false);
		int at = -1;

		if (!usable(mac, c)) {
			continue;
		}
		for (uint8_t b = 0; b < pt->n_backup; b++) {
			at = pt->backup[b].long_id == c->long_id ? (int)b : at;
		}
		if (at < 0 && pt->n_backup < ONRP_MAC_BACKUPS) {
			at = pt->n_backup++;
		}
		for (uint8_t b = 0; at < 0 && b < pt->n_backup; b++) {
			at = via < mac_pt_cost_through(mac, &pt->backup[b], false) ? (int)b : at;
		}
		if (at >= 0) {
			pt->backup[at] = *c;
		}
	}
}

static uint64_t period_ticks(const struct onrp_mac_ft_seen *c)
{
	int32_t ms = onrp_mac_cb_period_ms(c->cb_period);

	return ONRP_PHY_MS_TO_TICKS(ms > 0 ? (uint32_t)ms : 2000U);
}

/* Its next beacon from `now`: the window's time and half-width. */
static uint64_t next_beacon(struct onrp_mac *mac, uint64_t now, uint32_t *g)
{
	struct onrp_mac_pt_look *lk = &mac->pt.look;
	uint64_t p = period_ticks(&lk->tgt);
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_RX) + mac->env->margin;
	uint64_t t = lk->tgt.cb_stf + p;

	for (;;) {
		*g = (uint32_t)((t - lk->tgt.cb_stf) * PPM_MAX / 1000000U +
				ONRP_PHY_US_TO_TICKS(MAC_RX_GUARD_US));
		if (t >= earliest + *g) {
			return t;
		}
		t += p;
	}
}

static void plan_next(struct onrp_mac *mac, uint64_t now)
{
	uint32_t g;
	uint64_t t = next_beacon(mac, now, &g);

	mac->pt.look.wake = t - g - mac_wake_ahead(mac, ONRP_PHY_OP_RX);
}

static void drop(struct onrp_mac *mac, const char *why, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt.look;

	mac_log(mac, ONRP_MAC_LOG_INF, "PT: 0x%08x %s: stays with 0x%08x (5.7)",
		(unsigned int)lk->tgt.long_id, why, (unsigned int)mac->pt.ft.long_id);
	lk->tgt.long_id = 0;
	lk->wake = now + mac_pt_look_spacing(mac);
}

static bool cheaper(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *c, uint8_t margin)
{
	return (uint32_t)mac_pt_cost_through(mac, c, false) + margin < cost_now(mac);
}

static void measure(struct onrp_mac *mac, const struct onrp_mac_ft_seen *c, uint8_t margin,
		    uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt.look;

	lk->tgt = *c;
	lk->margin = margin;
	lk->count = (uint8_t)ONRP_MAX(mac->cfg.beacon.count_to_trigger, 1U) - 1U; /* the look's */
	mac_log(mac, ONRP_MAC_LOG_INF,
		"PT: 0x%08x on channel %u: cost %u through it, %u now — %u more beacons (5.7)",
		(unsigned int)c->long_id, c->carrier, mac_pt_cost_through(mac, c, false),
		cost_now(mac), lk->count);
	if (lk->count == 0) {
		mac_pt_look_measured(mac, now);
		return;
	}
	plan_next(mac, now);
}

void mac_pt_look_judge(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	struct onrp_mac_pt_look *lk = &pt->look;
	uint64_t after = ONRP_PHY_MS_TO_TICKS((uint64_t)mac->cfg.mesh.move_after_s * 1000U);
	const struct onrp_mac_ft_seen *best = NULL;

	backups_merge(mac);
	for (int i = 0; i < pt->n_cand; i++) {
		const struct onrp_mac_ft_seen *c = &pt->cand[i];

		if (c->long_id == lk->slow_id && !cheaper(mac, c, 0)) {
			lk->slow_id = 0; /* heard, and not cheaper: from the start */
		}
		if (usable(mac, c) &&
		    (best == NULL ||
		     mac_pt_cost_through(mac, c, false) < mac_pt_cost_through(mac, best, false))) {
			best = c;
		}
	}
	lk->wake = now + mac_pt_look_spacing(mac);
	if (best == NULL || !cheaper(mac, best, 0)) {
		return;
	}
	if (cheaper(mac, best, mac->cfg.mesh.move_gain)) {
		measure(mac, best, mac->cfg.mesh.move_gain, now);
	} else if (best->long_id != lk->slow_id) {
		lk->slow_id = best->long_id;
		lk->slow_since = now;
	} else if (now - lk->slow_since >= after) {
		measure(mac, best, 0, now); /* move_after_s */
	}
}

void mac_pt_look_measure(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt.look;
	uint32_t g;
	uint64_t t = next_beacon(mac, now, &g), s = t - g, e = t + g + MAC_CB_TAIL_TICKS, t0, t1;

	lk->carrier = lk->tgt.carrier;
	lk->heard = false;
	/* Whole, in time its cell leaves (T3 a); else this one is skipped. */
	if (!mac_ft_claim(mac->router_ft, MAC_CLAIM_WIN, s, e, e - s, &t0, &t1) ||
	    !mac_pt_look_open(mac, t0, t1)) {
		lk->tgt.cb_stf = t; /* where it would have been */
		plan_next(mac, now);
	}
}

void mac_pt_look_heard(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = &mac->pt;

	for (int i = 0; i < pt->n_cand; i++) {
		if (pt->cand[i].long_id == pt->look.tgt.long_id) {
			pt->look.tgt = pt->cand[i]; /* its cost, signal, time, RACH IE */
			pt->look.heard = true;
		}
	}
}

static void move(struct onrp_mac *mac)
{
	struct onrp_mac_pt_look *lk = &mac->pt.look;
	uint16_t was = cost_now(mac);

	if (!mac_pt_data_release(mac, ONRP_MAC_RELEASE_MOBILITY)) {
		return; /* nothing to send it on: stays */
	}
	mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_RELEASING);
	lk->moving = true;
	mac->stats.moves++;
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: moves from 0x%08x (cost %u) to 0x%08x (cost %u) (5.7)",
		(unsigned int)mac->pt.ft.long_id, was, (unsigned int)lk->tgt.long_id,
		mac_pt_cost_through(mac, &lk->tgt, false));
}

void mac_pt_look_measured(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt.look;

	if (lk->count != 0 && !lk->heard) {
		drop(mac, "not heard", now);
		return;
	}
	if (!cheaper(mac, &lk->tgt, lk->margin)) {
		drop(mac, "no longer cheaper", now);
		return;
	}
	if (lk->count != 0 && --lk->count != 0) {
		plan_next(mac, now);
		return;
	}
	move(mac);
	if (!lk->moving) {
		drop(mac, "cannot be released to", now);
	}
}

void mac_pt_look_released(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;

	if (!pt->look.moving) {
		return;
	}
	if (pt->cb_open) {
		/* Its old parent's beacon window (CB_M 0): not the new one's. */
		(void)onrp_phy_cancel(mac->env->phy, MAC_HANDLE(mac, MAC_H_PT_RX, pt->rx_seq));
		pt->rx_seq = (pt->rx_seq + 1U) & (MAC_LOOK_SEQ - 1U);
		pt->cb_open = false;
	}
	pt->t_cb = 0;
	/* As after a search that chose it (pt_search.c). */
	pt->cand[0] = pt->look.tgt;
	pt->n_cand = 1;
	mac->par.mcs = (uint8_t)ONRP_MIN(pt->cand[0].mcs, mac->env->fixed.mcs);
	mac_pt_grid_take(mac, &pt->cand[0]);
	mac_pt_cb_synced(mac, now);
}
