// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the update's airtime — the transfer region (rule O1,
 * <onrp/mac/xfer.h>, doc/stack/mac.org "The update's
 * airtime"). Part of the stack, no configuration (not C2).
 *
 *  - One child at a time transfers (ONRP_MAC_XFER_MAX): it gets nearly
 *    the frame — its UL part (its link's part length), the HARQ gap D,
 *    a DL part as long as the radio takes one transport block (TS 103
 *    636-3 5.3: the TBS at the child's highest MCS within the buffer
 *    every node has, ONRP_PHY_RX_MAX_LEN, and the caller's transfer TBs,
 *    onrp_mac_xfer_buf_set()), the guard G; every frame, Repetition 1.
 *  - Where: any first subslot whose span (UL part to the guard after the
 *    DL part) keeps off the beacon area and the door with its guard
 *    (others send there), the broadcast window, a router's every-frame
 *    reservations (its PT's parent window and transfer slot, T3) and the
 *    busy subslots (5.1.3). Of those the longest DL part, then the one
 *    fewest children's slots use, then the one with the fewest frames the
 *    FT keeps for itself (the response block in door frames, a router's PT
 *    slot and its parent's Cluster Beacon: the child's uplink goes unheard
 *    there); a tie by the first subslot from the Long RD ID (N1).
 *  - Children whose slot meets it are moved off it first (T3 c,
 *    ft_move.c; new slots keep off it, ft_alloc.c); the child is told once
 *    none is left there — a frame two children could send in never
 *    exists. Its own slot stays (both sides skip its frames) and leaves
 *    the region with the end (ft_xfer_api.c). The region stays kept
 *    MAC_XFER_KEEP_MS after the last transfer, so the next child's needs
 *    no move (impl.). Of the places for it, the one with fewest slots to
 *    move, then the one that meets fewest blocks of the grid (the most
 *    left for the children's slots).
 *  - Told and ended as the broadcast window (ft_win_tell.c); its
 *    occurrences: ft_occ.c; its DL TBs: ft_xtx.c; open, close, status,
 *    its IE, a new association: ft_xfer_api.c.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define SS              ONRP_PHY_SUBSLOTS_PER_FRAME
#define MAC_XFER_KEEP_MS 60000U /* the region kept after the last transfer (impl.) */
#define MAC_XFER_GONE    40U    /* frames: twice the PT's MAC_XFER_MISS and some */

static uint64_t bits(uint32_t lo, uint32_t n)
{
	return n >= 64U ? ~0ULL : ((1ULL << n) - 1U) << lo;
}

bool mac_ft_xfer_on(const struct onrp_mac_child *c)
{
	return c->used && c->xa.valid &&
	       (c->xfer == ONRP_MAC_XFER_ADD || c->xfer == ONRP_MAC_XFER_TOLD ||
		c->xfer == ONRP_MAC_XFER_END);
}

/* The child has the slot (told, or its end not told yet): it sends there in
 * every frame and listens for the answer, also when it always listens. */
bool mac_ft_xfer_knows(const struct onrp_mac_child *c)
{
	return c->used && c->xa.valid &&
	       (c->xfer == ONRP_MAC_XFER_TOLD || c->xfer == ONRP_MAC_XFER_END);
}

/* Its region is chosen (waiting for others to move off it, or served). */
static bool placed(const struct onrp_mac_child *c)
{
	return c->used && c->xa.valid && c->xfer != ONRP_MAC_XFER_NONE;
}

bool mac_ft_xfer_any(const struct onrp_mac *mac)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (placed(&mac->ft->child[i])) {
			return true;
		}
	}
	return false;
}

/* The region holds: a child has it, or it is kept for the next. */
static bool held(const struct onrp_mac *mac)
{
	const struct onrp_mac_ft_xg *g = &mac->ft->xg;

	return g->valid && (mac_ft_xfer_any(mac) || mac_now(mac) < g->keep_until);
}

uint64_t mac_ft_xfer_spans(const struct onrp_mac *mac)
{
	return held(mac) ? mac->ft->xg.span : 0U;
}

uint64_t mac_ft_xfer_mask(const struct onrp_mac *mac, uint32_t f)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (mac_ft_xfer_on(c) && f >= c->xa.first) {
			return mac->ft->xg.span;
		}
	}
	return 0U;
}

bool mac_ft_xfer_clash(const struct onrp_mac *mac, const struct onrp_mac_alloc *a,
		       const struct onrp_mac_child *self)
{
	(void)self; /* one region: no slot meets it, whoever asks */
	return a->valid && (mac_alloc_span(&mac->ft->fm, a) & mac_ft_xfer_spans(mac)) != 0U;
}

/* Children's slots (and old slots of those moving) in span, but self's:
 * both sides skip its own slot's frames (its slot leaves the region with
 * the end, onrp_mac_xfer_close()). */
static unsigned int load(const struct onrp_mac *mac, const struct onrp_mac_child *self,
			 uint64_t span)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	unsigned int n = 0;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (!c->used || c == self) {
			continue;
		}
		n += c->alloc.valid && (mac_alloc_span(fm, &c->alloc) & span) != 0U;
		n += c->moving && (mac_alloc_span(fm, &c->old) & span) != 0U;
	}
	return n;
}

/* Frames in 1000 the FT keeps for itself in span (it skips the slot there). */
static unsigned int own_frames(const struct onrp_mac *mac, uint64_t span)
{
	uint32_t e = mac->cfg.rach.every_frames;
	unsigned int n = 0;

	if (e != 0U && (span & mac_fmap_door_mask(&mac->ft->fm)) != 0U) {
		n += 1000U / e; /* the response block in door frames */
	}
	for (unsigned int i = 0; i < 2U; i++) { /* a router's PT slot, its parent's beacon */
		const struct onrp_mac_ft_resv *r = &mac->ft->resv[i];

		n += r->valid && r->repeat != 0U && mac_ft_resv_span(mac, i, span) ? 3000U / r->repeat
										    : 0U;
	}
	return n;
}

/* Blocks of the grid (the network's part) span meets. */
static unsigned int blocks(const struct onrp_mac *mac, uint64_t span)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	unsigned int n = 0;

	for (uint8_t b = 0; b < fm->blocks; b++) {
		n += (mac_fmap_span(fm, b) & span) != 0U;
	}
	return n;
}

/* The longest DL part the child's TBs take: up to 16 subslots (6.2.1),
 * the TBS at its highest MCS within what every node receives and the
 * transfer's buffers hold; its part length without them (no TBs of the
 * transfer, the link's only). */
static uint8_t dl_len(const struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	size_t cap = mac->ft->xtx.buf != NULL ? ONRP_MIN(mac->ft->xtx.cap, ONRP_PHY_RX_MAX_LEN) : 0U;
	uint8_t best = c->alloc.part;

	for (uint8_t n = c->alloc.part; cap != 0U && n <= ONRP_PHY_MAX_SUBSLOTS; n++) {
		int tbs = onrp_phy_tbs_bytes(c->mcs_max, n);

		if (tbs > 0 && (size_t)tbs <= cap) {
			best = n;
		}
	}
	return best;
}

static struct onrp_mac_ft_xg geometry(const struct onrp_mac *mac, uint8_t u, uint8_t ulen,
				      uint8_t dlen)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	uint8_t dl = (uint8_t)(u + ulen + fm->gap);

	return (struct onrp_mac_ft_xg){
		.valid = true, .ul = u, .ulen = ulen, .dl = dl, .dlen = dlen,
		.span = bits(u, (uint32_t)ulen + fm->gap + dlen + fm->guard),
	};
}

/* Where the region may go: not where others send or the cell keeps time. */
static bool allowed(const struct onrp_mac *mac, const struct onrp_mac_ft_xg *g)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	uint64_t door = mac_fmap_door_mask(fm) & ~mac_fmap_span(fm, fm->resp_block);
	uint64_t fixed = bits(0, fm->beacon_len) | door | mac_ft_resv_win_mask(mac) |
			 mac_ft_win_mask(mac, UINT32_MAX);

	return (g->span & fixed) == 0U &&
	       mac_ft_lms_free(mac, bits(g->ul, g->ulen) | bits(g->dl, g->dlen));
}

/* The region for c, or false: not while another child has it (its end
 * not told yet: it may still send there). */
static bool pick(const struct onrp_mac *mac, const struct onrp_mac_child *c,
		 struct onrp_mac_ft_xg *out)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	uint8_t ulen = c->alloc.part;
	unsigned int best = UINT32_MAX;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (&mac->ft->child[i] != c && placed(&mac->ft->child[i])) {
			return false;
		}
	}
	if (held(mac) && mac->ft->xg.ulen == ulen && mac->ft->xg.dlen == dl_len(mac, c) &&
	    allowed(mac, &mac->ft->xg)) {
		*out = mac->ft->xg; /* the one kept: its slots moved off already */
		return true;
	}
	for (uint8_t dlen = dl_len(mac, c); dlen >= ulen && best == UINT32_MAX; dlen--) {
		uint32_t w = (uint32_t)ulen + fm->gap + dlen + fm->guard;
		uint32_t n = w <= SS ? SS - w + 1U : 0U;
		uint32_t rot = n != 0U ? mac_alloc_hash(c->long_id) % n : 0U;

		for (uint32_t i = 0; i < n; i++) {
			struct onrp_mac_ft_xg g = geometry(mac, (uint8_t)((rot + i) % n), ulen, dlen);
			unsigned int score;

			if (!allowed(mac, &g)) {
				continue;
			}
			/* Slots to move first, then the grid's blocks it leaves the
			 * children's slots, then frames it cannot use. */
			score = load(mac, c, g.span) * 10000U + blocks(mac, g.span) * 1000U +
				own_frames(mac, g.span);
			if (score < best) {
				best = score;
				*out = g;
			}
		}
	}
	return best != UINT32_MAX;
}

/* c waits: its region chosen, the children in it moved off; told once
 * none is left there. A child asked to route starts its cell first (E1:
 * a scan of the channels, an association in FT Mode); its transfer after,
 * its cell's reservations known (T3). */
void mac_ft_xfer_place(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	struct onrp_mac_ft_xg *g = &mac->ft->xg;

	if (c->route == ONRP_MAC_ROUTE_ASKED) {
		return; /* again at the next frame's work (mac_ft_xfer_tick) */
	}

	if (!c->xa.valid) {
		struct onrp_mac_ft_xg n;

		if (!pick(mac, c, &n)) {
			return; /* none free now: again at the next frame's work */
		}
		n.keep_until = g->keep_until;
		*g = n;
		c->xa = (struct onrp_mac_alloc){.valid = true, .part = g->ulen, .repeat = 1};
		c->xgen = (uint8_t)(c->xgen + 1U);
		mac_log(mac, ONRP_MAC_LOG_INF,
			"transfer slot for 0x%08x: UL %u (%u subslots), DL %u (%u) every frame, "
			"%u slots to move off it",
			(unsigned int)c->long_id, g->ul, g->ulen, g->dl, g->dlen,
			load(mac, c, g->span));
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *d = &mac->ft->child[i];

		if (d->used && d != c && !d->moving && d->alloc.valid &&
		    (mac_alloc_span(fm, &d->alloc) & g->span) != 0U) {
			(void)mac_ft_move(mac, d, "the update's transfer slot");
		}
	}
	if (load(mac, c, g->span) != 0U) {
		return; /* told once they took their new slots */
	}
	c->xfer = ONRP_MAC_XFER_ADD;
	c->xa.first = mac_ft_frame_of(mac, mac_now(mac)) + 2U;
	c->d.x_occ = c->xa.first;
	mac_ft_lms_recheck(mac);
}

void mac_ft_xfer_tick(struct onrp_mac *mac)
{
	uint32_t f = mac_ft_frame_of(mac, mac_now(mac));
	bool any = false;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft->child[i];

		/* Its end not told, nothing heard there for MAC_XFER_GONE frames:
		 * it dropped the slot itself (pt_xfer.c, 16 answers missed) or
		 * it is gone (a restart) — the region is free (impl.). */
		if (c->used && c->xfer == ONRP_MAC_XFER_END && f > c->xa.first + MAC_XFER_GONE &&
		    f > c->d.x_heard + MAC_XFER_GONE) {
			c->xfer = ONRP_MAC_XFER_NONE;
			c->xa.valid = false;
		}
		if (c->used && c->xfer == ONRP_MAC_XFER_WAIT && c->alloc.valid) {
			mac_ft_xfer_place(mac, c);
		}
		any |= placed(c);
	}
	if (any) {
		mac->ft->xg.keep_until = mac_now(mac) + (uint64_t)MAC_XFER_KEEP_MS *
							       ONRP_PHY_TICKS_PER_MS;
	}
}
