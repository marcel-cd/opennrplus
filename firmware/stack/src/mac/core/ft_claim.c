// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the FT of a router: time its PT claims (rule T3 a).
 * While the cell runs and its PT has no parent — or is getting
 * one — every operation of the PT goes only into time the cell does not
 * use; so during the cell's first scan, when the PT has no slot
 * (then only the scan's frames are the cell's). The FT grants it
 * and keeps what it plans later off it: a claim counts as a reservation
 * (mac_ft_resv_hit(): an answer's block, a last-minute scan, a re-scan,
 * a new slot, the first scan's next run).
 *
 *  - What the cell uses in a frame (ft_busy.c), then the radio's gap and
 *    the margin on both sides.
 *  - At the subslot level, not whole frames: the cell's busy frames
 *    repeat with periods (the door 10, a router child 10, a child 100)
 *    that divide a beacon period (200), so whole frames would hide about
 *    a quarter of the parents for good — their beacons lock onto those
 *    frames (rule N1). Inside the free subslots of a busy frame a beacon
 *    is lost only when it meets what the cell does there (about 7 %).
 *  - Two claims at a time: a window (a search, a beacon) and random
 *    access (LBT, the request, the answer window).
 *  - A try of the PT's beside its association (pt_try.c) is random
 *    access of a frame and a half in a door it cannot choose; its own
 *    slot and the cell's door come again within frames (both every 10)
 *    and would keep it off the same door every time: they give way to it.
 *  - The same view (without the parent's broadcast window, which is the
 *    PT's own) decides whether the PT listens there.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S  ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)
#define SS ONRP_PHY_SUBSLOTS_PER_FRAME

static uint64_t bits(int32_t lo, int32_t hi)
{
	lo = ONRP_MAX(lo, 0);
	hi = ONRP_MIN(hi, (int32_t)SS);
	return hi <= lo ? 0U : (((1ULL << (hi - lo)) - 1U) << lo);
}

static uint64_t claim_bits(const struct onrp_mac *mac, const struct onrp_mac_ft_claim *c,
			   uint32_t f)
{
	uint64_t t = mac_ft_frame_time(mac, f);

	if (c->t1 <= t || c->t0 >= t + ONRP_PHY_FRAME_TICKS) {
		return 0;
	}

	int32_t lo = c->t0 > t ? (int32_t)((c->t0 - t) / S) : 0;
	int32_t hi = (int32_t)((ONRP_MIN(c->t1 - t, ONRP_PHY_FRAME_TICKS) + S - 1U) / S);

	return bits(lo, hi);
}

uint64_t mac_ft_claim_mask(const struct onrp_mac *mac, uint32_t f)
{
	return claim_bits(mac, &mac->ft->claim[0], f) | claim_bits(mac, &mac->ft->claim[1], f);
}

static bool grant(struct onrp_mac *mac, int kind, uint64_t a, uint64_t e, uint64_t *t0,
		  uint64_t *t1)
{
	mac->ft->claim[kind] = (struct onrp_mac_ft_claim){.t0 = a, .t1 = e};
	*t0 = a;
	*t1 = e;
	return true;
}

bool mac_ft_claim(struct onrp_mac *mac, int kind, uint64_t from, uint64_t until, uint64_t min,
		  uint64_t *t0, uint64_t *t1)
{
	uint64_t gap = (uint64_t)mac_radio_gap(mac) + mac->env->margin;
	uint64_t used_end = 0, a = 0;
	bool run = false;
	enum mac_busy view = kind == MAC_CLAIM_RA && mac->ft->follow->pt->look.trying ? MAC_BUSY_TRY
										      : MAC_BUSY_ALL;

	/* Frame by frame, subslot by subslot: the first stretch the cell (and
	 * the other claim) leaves, the radio's gap kept to what comes before
	 * and after it (asked for: at most a Cluster Beacon period). */
	for (uint32_t f = mac_ft_frame_of(mac, from > gap ? from - gap : 0);
	     mac_ft_frame_time(mac, f) < until + gap; f++) {
		uint64_t m = mac_ft_busy(mac, f, view) |
			     claim_bits(mac, &mac->ft->claim[kind ^ 1], f);
		uint64_t ft0 = mac_ft_frame_time(mac, f);

		for (uint32_t i = 0; i < SS; i++) {
			uint64_t ss = ft0 + i * S;

			if ((m >> i & 1U) == 0) {
				if (!run) {
					a = ONRP_MAX(ONRP_MAX(from, ss), used_end != 0 ? used_end + gap : 0U);
					run = true;
				}
				continue;
			}
			if (run && ss > gap && ONRP_MIN(until, ss - gap) > a &&
			    ONRP_MIN(until, ss - gap) - a >= min) {
				return grant(mac, kind, a, ONRP_MIN(until, ss - gap), t0, t1);
			}
			run = false;
			used_end = ss + S;
			if (ss >= until) {
				return false;
			}
		}
	}
	return run && until > a && until - a >= min && grant(mac, kind, a, until, t0, t1);
}

bool mac_ft_claim_meets(const struct onrp_mac *mac, const struct onrp_mac_alloc *a)
{
	uint64_t span = mac_alloc_span(&mac->ft->fm, a), now = mac_now(mac);
	/* The radio's gap, the margin, and a subslot: its windows open early,
	 * its answers close late (as busy() widens a block). */
	uint64_t gap = (uint64_t)mac_radio_gap(mac) + mac->env->margin + S;
	uint64_t lo = SS, hi = 0;

	for (uint32_t i = 0; i < SS; i++) {
		if ((span >> i & 1U) != 0) {
			lo = ONRP_MIN(lo, (uint64_t)i);
			hi = i + 1U;
		}
	}
	for (int k = 0; k < 2 && hi != 0 && a->repeat != 0; k++) {
		const struct onrp_mac_ft_claim *c = &mac->ft->claim[k];

		if (c->t1 <= now) {
			continue; /* over */
		}

		/* Only the slot's own frames: its first one in the claim's reach. */
		uint32_t f = mac_ft_frame_of(mac, c->t0 > gap ? c->t0 - gap : 0);

		f += (a->first % a->repeat + a->repeat - f % a->repeat) % a->repeat;
		for (; mac_ft_frame_time(mac, f) < c->t1 + gap; f += a->repeat) {
			uint64_t b = mac_ft_frame_time(mac, f);

			if (mac_alloc_in(a, f) && b + lo * S < c->t1 + gap && c->t0 < b + hi * S + gap) {
				return true;
			}
		}
	}
	return false;
}

/* [t0, t1) free of what the cell uses — win: as its PT's RX sees it,
 * without the PT's own times; else those too. */
static bool free_of(const struct onrp_mac *mac, uint64_t t0, uint64_t t1, bool win)
{
	/* The radio's gap, and the RX guard of what opens early or closes
	 * late; the margin is the shell's lead, not the radio's need. */
	uint64_t gap = (uint64_t)mac_radio_gap(mac) + MAC_RX_GUARD_TICKS;
	uint64_t a = t0 > gap ? t0 - gap : 0U, e = t1 + gap;

	/* The claims too (a look's windows). */
	for (uint32_t f = mac_ft_frame_of(mac, a); mac_ft_frame_time(mac, f) < e; f++) {
		uint64_t m = mac_ft_busy(mac, f, win ? MAC_BUSY_WIN : MAC_BUSY_ALL) |
			     mac_ft_claim_mask(mac, f);
		uint64_t ft0 = mac_ft_frame_time(mac, f);

		for (uint32_t i = 0; i < SS; i++) {
			if ((m >> i & 1U) != 0 && ft0 + i * S < e && ft0 + (i + 1U) * S > a) {
				return false;
			}
		}
	}
	return true;
}

bool mac_ft_cell_free(const struct onrp_mac *mac, uint64_t t0, uint64_t t1)
{
	return free_of(mac, t0, t1, true);
}

bool mac_ft_radio_free(const struct onrp_mac *mac, uint64_t t0, uint64_t t1)
{
	return free_of(mac, t0, t1, false);
}

void mac_ft_claim_note(struct onrp_mac *mac, int kind, uint64_t t0, uint64_t t1)
{
	mac->ft->claim[kind] = (struct onrp_mac_ft_claim){.t0 = t0, .t1 = t1};
}

void mac_ft_claim_end(struct onrp_mac *mac, int kind)
{
	mac->ft->claim[kind] = (struct onrp_mac_ft_claim){0};
}
