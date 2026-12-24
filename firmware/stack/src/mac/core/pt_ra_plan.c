// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: where a random access transmission goes (TS 103 636-4
 * 5.3.1, 5.3.3, 5.3.4; the procedure: pt_ra.c).
 *
 *  - The door from the latest RACH IE: start / length, every Repetition
 *    frames from the SFN value; valid for the smaller of two Cluster
 *    Beacon periods and its Validity (DECT_PROTECTED, impl. reading).
 *  - Start positions every STF + GI = 5 760 ticks from the door start;
 *    the backoff counts them, door after door, from the first one the
 *    radio can still reach.
 *  - Fit: the PDU (and MAX RACH Length) inside the rest of the door; if
 *    not, deferred to the next occurrence at a random position that fits.
 *  - Clear of the next Cluster Beacon window: the LBT, the transmission
 *    and the response window (from n + D + 1, one frame) (impl.).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define U ((uint64_t)MAC_STF_GI_TICKS)
#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

struct door {
	uint32_t first, every, until; /* frame counts; every 0 = once */
	uint8_t start, len, max_len;  /* subslots */
	uint16_t positions;
};

static bool door_get(const struct onrp_mac *mac, struct door *d)
{
	const struct onrp_mac_pt_ra *ra = &mac->pt->ra;
	const struct onrp_mac_rach *r = &ra->rach;
	uint32_t frames = 2U * mac_pt_ra_period(mac);

	if (!ra->rach_ok || r->repeat > ONRP_MAC_REPEAT_FRAMES || r->validity == 0) {
		return false;
	}
	d->len = (uint8_t)(r->res.len_slots ? 2U * r->res.length : r->res.length);
	d->start = r->res.start_subslot;
	d->max_len = (uint8_t)(r->max_len_slots ? 2U * r->max_rach_length : r->max_rach_length);
	d->every = r->repeat == ONRP_MAC_REPEAT_FRAMES ? r->repetition : 0U;
	d->first = ra->rach_frame + (r->sfn ? (uint8_t)(r->sfn_value - ra->rach_sfn) : 0U);
	if (r->repeat != ONRP_MAC_REPEAT_SINGLE && r->validity != 0xFF) {
		frames = ONRP_MIN(frames, (uint32_t)r->validity);
	}
	d->until = ra->rach_frame + frames;
	d->positions = (uint16_t)(((uint64_t)d->len * S + U - 1U) / U);
	return d->len > 0 && d->start + d->len <= ONRP_PHY_SUBSLOTS_PER_FRAME;
}

static uint64_t pos_time(const struct onrp_mac *mac, const struct door *d, uint32_t f, uint16_t p)
{
	return mac_pt_ra_frame_start(mac, f) + d->start * S + p * U;
}

static bool fits(const struct onrp_mac *mac, const struct door *d, uint16_t p)
{
	uint8_t n = mac->pt->ra.subslots;

	return (d->max_len == 0 || n <= d->max_len) && p * U + n * S <= d->len * S;
}

/* The next door occurrence after frame f; false past its validity. */
static bool next_door(const struct door *d, uint32_t *f)
{
	if (d->every == 0) {
		return false;
	}
	*f += d->every;
	return *f <= d->until;
}

uint64_t mac_pt_ra_window_open(const struct onrp_mac *mac, uint32_t f, uint64_t t)
{
	return onrp_phy_harq_resp_time(t, mac->pt->ra.subslots, mac_pt_ra_frame_start(mac, f),
				       mac_pt_ra_delay(mac));
}

uint64_t mac_pt_ra_window_len(const struct onrp_mac *mac)
{
	int n = onrp_phy_subslots_for(mac_sig_mcs(mac), ONRP_MAC_PDU_MAX);

	/* Data: the answer fills the link's length. */
	if (mac->pt->ra.job == MAC_RA_DATA) {
		n = ONRP_MAX(n, (int)mac->pt->lk.length);
	}

	uint64_t tail = n > 0 ? (uint64_t)n + 1U : (uint64_t)ONRP_PHY_MAX_SUBSLOTS;

	return ONRP_PHY_FRAME_TICKS + tail * S;
}

/* While it keeps its slot (a mode change): [lo, hi) not over one
 * of its occurrences either, the radio's gap and a subslot around them
 * (rule T3: one plan per radio; found in the simulator — the answer window of a
 * router giving its role back met a DL window of its slot every 10
 * frames). */
static bool slot_free(const struct onrp_mac *mac, uint64_t lo, uint64_t hi)
{
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);
	uint64_t gap = (c->timing_valid ? c->timing[onrp_phy_profile(mac->env->phy)].gap : 0U) + S;

	const struct onrp_mac_pt_data *d = &mac->pt->d;

	if (as->state != ONRP_MAC_ASSOC_DONE || !as->alloc.valid) {
		return true;
	}
	if (mac->pt->look.trying) {
		/* Its slot gives way to a try (pt_data.c), but for the
		 * occurrence the radio has already. */
		uint8_t ul, dl, ulen, dlen;

		mac_pt_occ_parts(mac, &ul, &dl, &ulen, &dlen);
		return !(d->occ_ul || d->occ_rx) || hi < d->occ_lo - gap ||
		       lo > mac_pt_frame_start(mac, d->occ_frame) + (uint64_t)(dl + dlen) * S + gap;
	}
	/* A transfer slot's occurrence planned already (later ones keep
	 * off what is planned here, pt_xfer.c). */
	if (d->occ_x && (d->occ_wake != 0 || d->occ_ul || d->occ_rx)) {
		uint64_t at = mac_pt_frame_start(mac, d->occ_frame);
		const struct onrp_mac_pt_xfer *x = &mac->pt->xfer;

		if (hi > at + x->ul * S - gap && lo < at + (uint64_t)(x->dl + x->dlen) * S + gap) {
			return false;
		}
	}
	for (uint32_t g = mac_pt_frame_of(mac, lo) - 1U; g <= mac_pt_frame_of(mac, hi); g++) {
		uint64_t at = mac_pt_frame_start(mac, g);

		if (mac_alloc_in(&as->alloc, g) && hi > at + as->ul_start * S - gap &&
		    lo < at + (uint64_t)(as->dl_start + as->len) * S + gap) {
			return false;
		}
	}
	return true;
}

/* LBT, transmission and (requests) the response window stay clear of
 * the Cluster Beacon window and its own slot, and in time its FT grants
 * while its cell runs (rule T3 a). */
static bool clear(struct onrp_mac *mac, uint32_t f, uint64_t t)
{
	uint64_t lo = t - U, hi = t + mac->pt->ra.subslots * S, clo, chi, a, e;

	if (mac->pt->ra.job == MAC_RA_REQUEST || mac->pt->ra.job == MAC_RA_DATA) {
		hi = mac_pt_ra_window_open(mac, f, t) + mac_pt_ra_window_len(mac);
	}
	if ((mac_pt_cb_window(mac, &clo, &chi) && hi >= clo && lo <= chi) ||
	    !slot_free(mac, lo, hi)) {
		return false;
	}
	/* A try: with a parent and its slot, so asked of its cell always. */
	return mac->pt->look.trying ? mac_pt_cell_claim(mac, MAC_CLAIM_RA, lo, hi, hi - lo, &a, &e)
				    : mac_pt_claim(mac, MAC_CLAIM_RA, lo, hi, hi - lo, &a, &e);
}

uint64_t mac_pt_ra_first(const struct onrp_mac *mac, uint64_t now, uint32_t doors)
{
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_TX) + U + mac->env->margin;
	struct door d;
	uint32_t f, at;
	uint16_t p = 0;

	if (!door_get(mac, &d)) {
		return 0;
	}
	f = d.first;
	at = mac_pt_ra_frame_of(mac, earliest);
	if (d.every != 0 && at > f) {
		f += (at - f) / d.every * d.every;
	}
	while (pos_time(mac, &d, f, p) < earliest || doors != 0) {
		if (pos_time(mac, &d, f, p) >= earliest) {
			doors--;
			p = d.positions; /* a door for what goes before */
		}
		if (++p >= d.positions) {
			p = 0;
			if (!next_door(&d, &f)) {
				return 0;
			}
		}
	}
	return pos_time(mac, &d, f, p);
}

void mac_pt_ra_plan(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_TX) + U + mac->env->margin;
	struct door d;
	uint32_t f;
	uint16_t p;

	ra->wake = 0;
	if (!door_get(mac, &d)) {
		return; /* waits for the next Cluster Beacon's RACH IE */
	}
	/* The cursor on a door occurrence of this RACH IE, reachable. */
	f = ra->cur_frame < d.first ? d.first : ra->cur_frame;
	if (d.every != 0 && (f - d.first) % d.every != 0) {
		f = d.first + ((f - d.first) / d.every + 1U) * d.every;
		ra->cur_pos = 0;
	}
	p = f == ra->cur_frame ? ra->cur_pos : 0;
	while (f <= d.until && pos_time(mac, &d, f, p) < earliest) {
		if (++p >= d.positions) {
			p = 0;
			if (!next_door(&d, &f)) {
				return;
			}
		}
	}
	/* rachBackOff runs through the door positions only. */
	for (; ra->backoff > 0; ra->backoff--) {
		if (++p < d.positions) {
			continue;
		}
		p = 0;
		if (!next_door(&d, &f)) {
			return;
		}
	}
	if (f > d.until) {
		return;
	}
	if (!fits(mac, &d, p) || !clear(mac, f, pos_time(mac, &d, f, p))) {
		/* Deferred to the next occurrence, a random position that fits. */
		uint16_t nfit = 0;

		while (nfit < d.positions && fits(mac, &d, nfit)) {
			nfit++;
		}
		do {
			if (nfit == 0 || !next_door(&d, &f)) {
				return;
			}
			p = (uint16_t)(mac->env->random(mac->env->ctx) % nfit);
		} while (!clear(mac, f, pos_time(mac, &d, f, p)));
	}
	ra->need_plan = false;
	ra->cur_frame = f;
	ra->cur_pos = p;
	ra->tx_frame = f;
	ra->tx_time = pos_time(mac, &d, f, p);
	ra->wake = ra->tx_time - U - mac_wake_ahead(mac, ONRP_PHY_OP_TX);
	if (mac->pt->look.trying) {
		mac_pt_data_realloc(mac, now); /* its slot's next occurrence, off it */
	}
}

bool mac_pt_cb_window(const struct onrp_mac *mac, uint64_t *lo, uint64_t *hi)
{
	const struct onrp_mac_pt_state *pt = mac->pt;
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);
	uint32_t gap = c->timing_valid ? c->timing[onrp_phy_profile(mac->env->phy)].gap : 0;
	uint32_t g = mac_pt_grid_guard(mac, pt->n_next);

	if (mac->state != ONRP_MAC_STATE_SYNCED || pt->expect == 0) {
		return false;
	}
	*lo = pt->expect - g - gap - mac->env->margin;
	*hi = pt->expect + g + MAC_CB_TAIL_TICKS + gap + mac->env->margin;
	return true;
}
