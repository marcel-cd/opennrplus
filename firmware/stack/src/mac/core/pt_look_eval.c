// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the PT of a router: what a look found, and what comes of it
 * (TS 103 636-4 5.7; doc/stack/mesh.org sections 6 and 7).
 *
 *  - Cheaper: the cost through an FT heard (mesh_cost.c: its cost, the
 *    link estimated from its beacon, its own; rule L1: not its own child,
 *    not "no route") against the cost through its parent (the link
 *    measured). Lower by more than mesh.move_gain, or lower at all on
 *    every look for mesh.move_after_s (pt_cheaper.c; RPL-lite's rule): it
 *    may be measured, the cheapest of those. An unmeasured link counts as
 *    2 transmissions, so two equal parents never trade places.
 *  - Measured (5.7): a window at each of its next Cluster Beacons, one
 *    at least; heard and still so countToTrigger times in a row (the
 *    look's counts), and with a door to ask at (5.7: "if it enables
 *    association"): it is tried, and the router moves if it takes it
 *    (pt_try.c). Its beacons also give its frame rate, so the new slot is
 *    used at once. Once not, or not heard: reset (5.7), dropped until a
 *    look finds it again. 5.7 counts beacons heard RELATIVE_QUALITY above
 *    the parent's; in a mesh the shorter path counts, not the stronger
 *    signal (rule A1) — the count is kept (impl.). A window its cell has
 *    the time of (rule T3 a) does not count, SKIP_MAX of them in a row
 *    end it.
 *  - Not measured: an FT that says it is full (it would refuse), one
 *    that gave no valid answer lately (pt_trust.c), one whose beacons lie
 *    where the cell's own do (ft_plan.c), none at all for a while after a
 *    move that failed (pt_try.c).
 *  - Backups: the cheapest two FTs its looks heard, kept fresh.
 */

#include <onrp/mac/codes.h>
#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define PPM_MAX  MAC_CLOCK_PPM_MAX
/* Measuring windows in a row without a place (impl.): half a minute; what
 * is in the way now and then only (a last-minute scan) is over by then. */
#define SKIP_MAX 15U

static uint16_t cost_now(const struct onrp_mac *mac)
{
	return mac_pt_cost_through(mac, &mac->pt->ft, mac->pt->link_q != 0);
}

static bool usable(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *c)
{
	return c->has_cb && c->long_id != mac->pt->ft.long_id && !mac_pt_ft_weak(c) &&
	       mac_pt_allowed(mac, c);
}

/* The cheapest two of its backups and this look's FTs (section 6). */
static void backups_merge(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = mac->pt;

	for (int i = 0; i < pt->n_cand; i++) {
		const struct onrp_mac_ft_seen *c = &pt->cand[i];
		uint16_t via = mac_pt_cost_through(mac, c, false);
		int at = -1;

		if (!usable(mac, c) || mac_pt_trust(mac, c->long_id) == MAC_TRUST_DOUBT) {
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

/* Its next beacon from `now`: the window's time and half-width. */
static uint64_t next_beacon(struct onrp_mac *mac, uint64_t now, uint32_t *g)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;
	uint64_t p = (uint64_t)mac_pt_period_of(mac, &lk->tgt) * ONRP_PHY_FRAME_TICKS;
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

	mac->pt->look.wake = t - g - mac_wake_ahead(mac, ONRP_PHY_OP_RX);
}

static void drop(struct onrp_mac *mac, const char *why, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	mac_log(mac, ONRP_MAC_LOG_INF, "PT: 0x%08x %s: stays with 0x%08x (5.7)",
		(unsigned int)lk->tgt.long_id, why, (unsigned int)mac->pt->ft.long_id);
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
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	lk->tgt = *c;
	lk->skipped = 0;
	lk->stf0 = c->cb_stf;
	lk->margin = margin;
	/* The look's counts; one more at least, so its door, its Beacon Nonce
	 * and its time are fresh when it is asked. */
	lk->count = (uint8_t)ONRP_MAX(mac->cfg.beacon.count_to_trigger, 2U) - 1U;
	mac_log(mac, ONRP_MAC_LOG_INF,
		"PT: 0x%08x on channel %u: cost %u through it, %u now — %u more beacons (5.7)",
		(unsigned int)c->long_id, c->carrier, mac_pt_cost_through(mac, c, false),
		cost_now(mac), lk->count);
	plan_next(mac, now);
}

/* c may be measured: cheaper long enough, or by enough — but after a move
 * that failed no longer by enough alone (impl.: a new ID in each look
 * would be tried after each pause; an FT that is there was heard all
 * through the pause, which is no shorter than move_after_s). */
static bool due(struct onrp_mac *mac, const struct onrp_mac_ft_seen *c, uint8_t *margin)
{
	uint8_t gain = mac->cfg.mesh.move_gain;
	bool longer = mac_pt_cheaper_long(mac, c);

	*margin = longer ? 0U : gain;
	return longer || (mac->pt->look.fails == 0U && cheaper(mac, c, gain));
}

void mac_pt_look_judge(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	struct onrp_mac_pt_look *lk = &pt->look;
	const struct onrp_mac_ft_seen *best = NULL;
	uint8_t margin = 0, m;

	backups_merge(mac);
	mac_pt_cheaper_looked(mac);
	for (int i = 0; i < pt->n_cand; i++) {
		const struct onrp_mac_ft_seen *c = &pt->cand[i];

		if (!cheaper(mac, c, 0) || mac_pt_trust(mac, c->long_id) == MAC_TRUST_DOUBT) {
			mac_pt_cheaper_not(mac, c->long_id);
			continue;
		}
		if (!usable(mac, c) || !due(mac, c, &m) || c->full ||
		    !mac_ft_plan_fits(MAC_CELL(mac), c, NULL)) {
			continue;
		}
		if (best == NULL ||
		    mac_pt_cost_through(mac, c, false) < mac_pt_cost_through(mac, best, false)) {
			best = c;
			margin = m;
		}
	}
	lk->wake = now + mac_pt_look_spacing(mac);
	if (best != NULL && now >= lk->not_before) {
		measure(mac, best, margin, now);
	}
}

void mac_pt_look_measure(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;
	uint32_t g;
	uint64_t t = next_beacon(mac, now, &g), s = t - g, e = t + g + MAC_CB_TAIL_TICKS, t0, t1;

	lk->carrier = lk->tgt.carrier;
	lk->heard = false;
	/* Whole, in time its cell leaves (T3 a); else this one is skipped. */
	if (mac_pt_cell_claim(mac, MAC_CLAIM_WIN, s, e, e - s, &t0, &t1) &&
	    mac_pt_look_open(mac, t0, t1)) {
		lk->skipped = 0;
	} else if (++lk->skipped < SKIP_MAX) {
		lk->tgt.cb_stf = t; /* where it would have been */
		plan_next(mac, now);
	} else {
		/* Beacons keep their place in the cell's frames: waiting on,
		 * it would never look around again. */
		drop(mac, "cannot be measured beside its cell", now);
	}
}

void mac_pt_look_heard(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	struct onrp_mac_pt_look *lk = &pt->look;

	for (int i = 0; i < pt->n_cand; i++) {
		if (pt->cand[i].long_id == lk->tgt.long_id) {
			uint64_t span = pt->cand[i].cb_stf - lk->stf0;

			lk->tgt = pt->cand[i]; /* its cost, signal, time, RACH IE */
			lk->drift_ppb = mac_pt_grid_rate(
				span, (uint32_t)((span + ONRP_PHY_FRAME_TICKS / 2U) /
						 ONRP_PHY_FRAME_TICKS));
			lk->heard = true;
		}
	}
}

void mac_pt_look_measured(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	if (!lk->heard) {
		drop(mac, "not heard", now);
	} else if (!cheaper(mac, &lk->tgt, lk->margin)) {
		drop(mac, "no longer cheaper", now);
	} else if (--lk->count != 0) {
		plan_next(mac, now);
	} else if (!lk->tgt.has_rach || !lk->tgt.has_nonce || mac->pt->ra.job != MAC_RA_NONE) {
		drop(mac, "cannot be asked", now);
	} else {
		mac_pt_try_start(mac, now);
	}
}
