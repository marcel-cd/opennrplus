// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the FT of a router: the times its PT uses, kept free in the
 * cell's frames (rule T3; ft_follow.c makes the plan). A reservation is
 * subslots [lo, hi) of the frames first + j × repeat; lo < 0 reaches into
 * the frame before, hi > 48 into the frame after — three parts, each in
 * its own frames. Whether two periodic sets of frames meet is decided by
 * their phases modulo the gcd of their periods (Chinese remainder
 * theorem, as alloc.c does for children).
 *
 * The parent's broadcast window (resv[2], plan 7.1b) is one too while
 * the PT listens there, and the PT's transfer slot (resv[3], 7.1c) while
 * it has one: children's slots, answers and claims keep off them; the
 * cell's beacons, door and whole-frame measurements do not (they are
 * planned for good, these are not) — the PT then does not listen or send
 * in that frame (pt_win_rx.c, pt_xfer.c).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define SS ((int32_t)ONRP_PHY_SUBSLOTS_PER_FRAME)

static uint64_t bits(int32_t lo, int32_t hi)
{
	return hi <= lo ? 0U : (((1ULL << (hi - lo)) - 1U) << lo);
}

/* Part k of r: in its own frames (0), in the frame before (-1) or after
 * (1) them; the frames carrying it are first + k + j × repeat. */
static uint64_t part(const struct onrp_mac_ft_resv *r, int k)
{
	if (k < 0) {
		return r->lo < 0 ? bits(SS + r->lo, SS) : 0U;
	}
	if (k > 0) {
		return r->hi > SS ? bits(0, r->hi - SS) : 0U;
	}
	return bits(ONRP_MAX(r->lo, 0), ONRP_MIN((int32_t)r->hi, SS));
}

static uint32_t part_first(const struct onrp_mac_ft_resv *r, int k)
{
	return (r->first + r->repeat + (uint32_t)(int32_t)k) % r->repeat;
}

/* Frames ≡ a (mod p) and ≡ b (mod q) meet (Chinese remainder theorem). */
static bool cong(uint32_t a, uint32_t p, uint32_t b, uint32_t q)
{
	uint32_t g = mac_gcd(p, q);

	return g == 0U || a % g == b % g;
}

/* The PT's own times (the slot, the parent's Cluster Beacon); with the
 * parent's window. */
#define OWN 2U
#define ALL ONRP_MAC_FT_RESV

/* Frame f, before frame 0 too (f < 0), has a subslot in mask reserved by
 * one of the first n. */
static bool hit(const struct onrp_mac *mac, int64_t f, uint64_t mask, unsigned int n)
{
	for (unsigned int i = 0; i < n; i++) {
		const struct onrp_mac_ft_resv *r = &mac->ft.resv[i];

		for (int k = -1; r->valid && k <= 1; k++) {
			int64_t rem = f % (int64_t)r->repeat;

			if ((mask & part(r, k)) != 0 &&
			    (uint32_t)(rem < 0 ? rem + r->repeat : rem) == part_first(r, k)) {
				return true;
			}
		}
	}
	return false;
}

bool mac_ft_resv_hit(const struct onrp_mac *mac, uint32_t f, uint64_t mask)
{
	return hit(mac, f, mask, ALL) || (mac_ft_claim_mask(mac, f) & mask) != 0; /* T3 a */
}

static bool own_hit(const struct onrp_mac *mac, uint32_t f, uint64_t mask)
{
	return hit(mac, f, mask, OWN) || (mac_ft_claim_mask(mac, f) & mask) != 0;
}

bool mac_ft_resv_part(const struct onrp_mac *mac, uint32_t f, uint8_t a, uint8_t n)
{
	int32_t g = mac->ft.fm.guard;
	uint64_t gap = mac_radio_gap(mac); /* the radio's need, the RSSI on time */
	uint64_t t0 = mac_ft_frame_time(mac, f) + (uint64_t)a * ONRP_PHY_SUBSLOT_TICKS;

	/* An operation of the whole frame f, and the radio's gap past its
	 * edges: a last-minute scan ended a subslot before the PT's uplink
	 * at the start of the next frame (simulator, a hall, 4.5d). Not a
	 * frame the cell's broadcast window sends in, nor where its PT
	 * listens in its parent's already (plan 7.1b). */
	return own_hit(mac, f, ~0ULL) || own_hit(mac, f + 1U, bits(0, g)) ||
	       (f > 0U && own_hit(mac, f - 1U, bits(SS - g, SS))) || mac_ft_win_tx_in(mac, f) ||
	       (mac->ft.follow != NULL &&
		mac_pt_win_meets(mac->ft.follow, t0 > gap ? t0 - gap : 0,
				 t0 + (uint64_t)n * ONRP_PHY_SUBSLOT_TICKS + gap));
}

bool mac_ft_resv_frame(const struct onrp_mac *mac, uint32_t f)
{
	return mac_ft_resv_part(mac, f, 0U, SS);
}

static uint64_t mask_n(const struct onrp_mac *mac, uint32_t f, unsigned int n)
{
	uint64_t m = 0;

	for (unsigned int i = 0; i < n; i++) {
		const struct onrp_mac_ft_resv *r = &mac->ft.resv[i];

		for (int k = -1; r->valid && k <= 1; k++) {
			m |= f % r->repeat == part_first(r, k) ? part(r, k) : 0U;
		}
	}
	return m;
}

uint64_t mac_ft_resv_mask(const struct onrp_mac *mac, uint32_t f)
{
	return mask_n(mac, f, ALL);
}

uint32_t mac_ft_follow_pre_lms(const struct onrp_mac *mac)
{
	uint32_t k = 2U;

	while (mac->ft.follow != NULL && k < MAC_LMS_SEARCH && hit(mac, -(int64_t)k, ~0ULL, OWN)) {
		k++;
	}
	return k;
}

/* Some frame ≡ phase (mod period) has a reserved subslot in mask. */
bool mac_ft_resv_meets(const struct onrp_mac *mac, uint32_t phase, uint32_t period, uint64_t mask)
{
	for (unsigned int i = 0; i < OWN; i++) { /* beacons, door: planned for good */
		const struct onrp_mac_ft_resv *r = &mac->ft.resv[i];

		for (int k = -1; r->valid && k <= 1; k++) {
			if ((mask & part(r, k)) != 0 &&
			    cong(phase, period, part_first(r, k), r->repeat)) {
				return true;
			}
		}
	}
	return false;
}

bool mac_ft_resv_span(const struct onrp_mac *mac, unsigned int i, uint64_t span)
{
	const struct onrp_mac_ft_resv *r = &mac->ft.resv[i];

	return r->valid && ((part(r, -1) | part(r, 0) | part(r, 1)) & span) != 0U;
}

bool mac_ft_resv_clash(const struct onrp_mac *mac, const struct onrp_mac_alloc *a)
{
	uint64_t span = a->valid ? mac_alloc_span(&mac->ft.fm, a) : 0U;

	for (unsigned int i = 0; i < ONRP_MAC_FT_RESV && span != 0; i++) {
		const struct onrp_mac_ft_resv *r = &mac->ft.resv[i];

		for (int k = -1; r->valid && k <= 1; k++) {
			if ((span & part(r, k)) != 0 &&
			    mac_alloc_meets(a, part_first(r, k), r->repeat)) {
				return true;
			}
		}
	}
	return false;
}

static int32_t floor_div(int64_t a, int64_t b)
{
	return (int32_t)(a >= 0 ? a / b : -((-a + b - 1) / b));
}

/* Subslots [lo, hi) of the parent's frames first + j × repeat, in the
 * cell's: its frame n + off, delta later, is our frame n (rule N1: delta
 * within half a frame) — rounded out to whole subslots. */
static struct onrp_mac_ft_resv map(const struct onrp_mac *mac, int32_t lo, int32_t hi,
				   uint32_t first, uint32_t repeat)
{
	const int64_t s = ONRP_PHY_SUBSLOT_TICKS;
	int32_t l = floor_div((int64_t)lo * s - mac->ft.delta, s);
	int32_t h = -floor_div(-((int64_t)hi * s - mac->ft.delta), s);
	/* off may be "negative" (the PT counts from its lock, 4.5c). */
	int64_t ph = ((int64_t)first - (int64_t)(int32_t)mac->ft.off) % (int64_t)repeat;
	uint32_t f = (uint32_t)(ph < 0 ? ph + (int64_t)repeat : ph);

	if (l >= SS) { /* all in our next frame */
		l -= SS;
		h -= SS;
		f = (f + 1U) % repeat;
	} else if (h <= 0) { /* all in our frame before */
		l += SS;
		h += SS;
		f = (f + repeat - 1U) % repeat;
	}
	return (struct onrp_mac_ft_resv){
		.valid = true, .lo = (int8_t)l, .hi = (int8_t)h, .repeat = repeat, .first = f};
}

/* The PT's slot in the cell's frames. */
struct onrp_mac_ft_resv mac_ft_resv_slot(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_assoc *as = &mac->ft.follow->pt.as;
	uint32_t r = as->alloc.repeat;

	if (as->state != ONRP_MAC_ASSOC_DONE || !as->alloc.valid || r == 0) {
		return (struct onrp_mac_ft_resv){0};
	}
	return map(mac, (int32_t)as->ul_start - 1,
		   (int32_t)(as->dl_start + as->len + mac->ft.fm.guard + 1U), as->alloc.first, r);
}

/* The parent's Cluster Beacon window as its PT opens it (pt_cb.c: T2's
 * guard, the beacon's tail), the radio's gap and the margin on both
 * sides, and a subslot either side for the cell's phase (T3). One
 * subslot either side was too little once a router follows every beacon
 * (CB_M 0, 4.5c): the window's end and its door's start came 23 500
 * ticks apart, the radio needs 26 956 (simulator). */
struct onrp_mac_ft_resv mac_ft_resv_beacon(const struct onrp_mac *mac, uint32_t cp)
{
	const int64_t s = ONRP_PHY_SUBSLOT_TICKS;
	int64_t edge = (int64_t)mac_t2_guard(mac->ft.follow) + mac_radio_gap(mac) + mac->env->margin;
	int32_t pre = 1 + (int32_t)((edge + s - 1) / s);
	int32_t post = 1 + (int32_t)((MAC_CB_TAIL_TICKS + edge + s - 1) / s);

	return map(mac, -pre, post, mac->ft.follow->pt.cb_frame, cp);
}

/* The parent's broadcast window as the PT listens there (pt_win_rx.c:
 * t2.guard_us either side, within a subslot), the radio's gap after it
 * (the guard), a subslot either side for the cell's phase (T3). */
struct onrp_mac_ft_resv mac_ft_resv_win(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_win *w = &mac->ft.follow->pt.win;

	if (!w->on) {
		return (struct onrp_mac_ft_resv){0};
	}
	return map(mac, (int32_t)w->start - 1, (int32_t)(w->start + w->len + mac->ft.fm.guard + 1U),
		   0U, 1U);
}

/* Its transfer slot from its parent as its PT uses it (pt_xfer.c: its UL
 * part to its DL part, t2.guard_us either side), the radio's gap after
 * it, a subslot either side for the cell's phase (T3; plan 7.1c). */
struct onrp_mac_ft_resv mac_ft_resv_xfer(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_xfer *x = &mac->ft.follow->pt.xfer;

	if (!x->on) {
		return (struct onrp_mac_ft_resv){0};
	}
	return map(mac, (int32_t)x->ul - 1, (int32_t)(x->dl + x->dlen + mac->ft.fm.guard + 1U), 0U,
		   1U);
}

uint64_t mac_ft_resv_win_mask(const struct onrp_mac *mac)
{
	uint64_t m = 0;

	for (unsigned int i = 2; i < ONRP_MAC_FT_RESV; i++) { /* the window, the transfer slot */
		const struct onrp_mac_ft_resv *r = &mac->ft.resv[i];

		m |= r->valid ? part(r, -1) | part(r, 0) | part(r, 1) : 0U; /* every frame */
	}
	return m;
}

/* The reservation and two subslots more before it: its margin subslot
 * leaves less than the radio's gap and an RX guard to an operation that
 * ends there (mac_ft_cell_free()); after it its guard G does. */
uint64_t mac_ft_resv_win_keep(const struct onrp_mac *mac)
{
	uint64_t m = mac_ft_resv_win_mask(mac);

	return m | (m >> 1) | (m >> 2);
}

void mac_ft_resv_run(uint64_t used, uint8_t lo, uint8_t hi, uint8_t *a, uint8_t *n)
{
	uint8_t run = 0;

	*a = lo;
	*n = 0;
	for (uint8_t s = lo; s < hi; s++) {
		run = (used >> s & 1U) == 0U ? (uint8_t)(run + 1U) : 0U;
		if (run > *n) {
			*n = run;
			*a = (uint8_t)(s + 1U - run);
		}
	}
}

bool mac_ft_resv_room(const struct onrp_mac *mac, uint64_t t, uint64_t *lo, uint64_t *hi)
{
	const struct onrp_mac_ft_resv *r = &mac->ft.resv[1];
	const int64_t s = ONRP_PHY_SUBSLOT_TICKS;
	int64_t edge = (int64_t)mac_radio_gap(mac) + (int64_t)mac->env->margin;
	int64_t f = mac_ft_frame_of(mac, t);

	for (int64_t g = ONRP_MAX(f - 1, 0); r->valid && g <= f + 1; g++) {
		int64_t ft0 = (int64_t)mac_ft_frame_time(mac, (uint32_t)g);
		int64_t a = ft0 + r->lo * s + edge, e = ft0 + r->hi * s - edge;

		if (g % r->repeat == r->first && a <= (int64_t)t && (int64_t)t < e) {
			*lo = (uint64_t)a;
			*hi = (uint64_t)e;
			return true;
		}
	}
	return false;
}
