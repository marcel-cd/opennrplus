// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the update's transfer slot from its parent (rule O1,
 * plan 7.1c; <onrp/mac/xfer.h>, doc/stack/mac.org "The update's
 * airtime").
 *
 *  - Taken from a Resource Allocation IE in a DL TB of its parent (TS
 *    103 636-4 6.4.3.3): Allocation Type DL + UL, Add 1, Repeat 001 with
 *    Repetition 1 — the UL and DL parts every frame from the one its SFN
 *    names after the frame it came in, the UL part as long as its slot's
 *    (impl.: its TBs are built for that length), the DL part as long as
 *    or longer than that, up to 16 subslots with a TB its radio takes
 *    (ONRP_PHY_RX_MAX_LEN): the update's TBs. Anything else with Add 1
 *    and DL + UL is not one of ours (impl.).
 *  - Its occurrences (pt_data.c): in every frame its own slot does not
 *    take, clear of a Cluster Beacon window, of random access it planned
 *    and — a router — of its cell's operations (T3: the cell keeps the
 *    slot free, ft_resv.c; its beacons do not give way); there it always
 *    sends (its Block Requests, else an empty PDU, so the parent's answer
 *    can carry a block) and listens for the answer.
 *  - Ends: an IE with Add 0 (the parent's end; it ends the window too),
 *    the association going (5.8.6), and MAC_XFER_MISS answers missed in
 *    a row (impl.: an end that got lost must not keep a node sending in
 *    every frame). A missed answer here is not a missed response of the
 *    link (loss.max_missed): the parent may take a frame for its own work.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)
#define MAC_XFER_MISS 16U /* answers missed in a row before it drops the slot (impl.) */

static void router(struct onrp_mac *mac)
{
	if (mac->router_ft != NULL) {
		mac_ft_win_parent(mac->router_ft); /* T3: its cell keeps it free */
	}
}

static uint8_t len_of(const struct onrp_mac_resource *r)
{
	return (uint8_t)(r->len_slots ? 2U * r->length : r->length);
}

void mac_pt_xfer_take(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r, uint32_t f,
		      uint64_t now)
{
	struct onrp_mac_pt_xfer *x = &mac->pt.xfer;
	const struct onrp_mac_pt_assoc *as = &mac->pt.as;
	uint8_t dl = r->res[0].start_subslot, ul = r->res[1].start_subslot;
	uint8_t dlen = len_of(&r->res[0]);
	uint8_t d = (uint8_t)(r->sfn_value - mac_pt_frame_sfn(mac, f));
	int tbs = onrp_phy_tbs_bytes(mac->env->fixed.mcs, dlen);

	if (r->alloc_type != ONRP_MAC_ALLOC_DL_UL || r->repeat != ONRP_MAC_REPEAT_FRAMES ||
	    r->repetition != 1U || !r->sfn || r->id || !as->alloc.valid ||
	    len_of(&r->res[1]) != as->len || dlen < as->len || dlen > ONRP_PHY_MAX_SUBSLOTS ||
	    (dlen > as->len && (tbs <= 0 || tbs > (int)ONRP_PHY_RX_MAX_LEN)) ||
	    (uint32_t)dl + dlen > ONRP_PHY_SUBSLOTS_PER_FRAME || ul + as->len > dl) {
		return;
	}
	if (x->on && x->ul == ul && x->dl == dl && x->dlen == dlen) {
		return; /* told again */
	}
	*x = (struct onrp_mac_pt_xfer){.on = true, .ul = ul, .dl = dl, .len = as->len,
				       .dlen = dlen, .first = f + (d != 0U ? d : 256U),
				       .sent = x->sent, .answered = x->answered, .on_at = now,
				       .got = x->got};
	mac_log(mac, ONRP_MAC_LOG_INF,
		"PT: transfer slot of 0x%08x: UL %u (%u subslots), DL %u (%u) every frame from "
		"frame %u",
		(unsigned int)mac->pt.ft.long_id, ul, x->len, dl, dlen, (unsigned int)x->first);
	router(mac);
	mac_pt_data_realloc(mac, now); /* its next occurrence may come sooner */
}

bool mac_pt_xfer_end(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r)
{
	struct onrp_mac_pt_xfer *x = &mac->pt.xfer;

	if (x->on) {
		mac_pt_xfer_drop(mac, "its parent ended it");
		x->stale = false;
		return true;
	}
	if (x->stale && mac_pt_own_slot(mac, r)) {
		x->stale = false; /* the end it had not heard */
		return true;
	}
	return false;
}

void mac_pt_xfer_drop(struct onrp_mac *mac, const char *why)
{
	struct onrp_mac_pt_xfer *x = &mac->pt.xfer;

	if (!x->on) {
		return;
	}
	x->on = false;
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: transfer slot of 0x%08x ends: %s",
		(unsigned int)mac->pt.ft.long_id, why);
	router(mac);
	if (mac->pt.as.state == ONRP_MAC_ASSOC_DONE) {
		mac_pt_route_again(mac); /* E1: its parent made no router meanwhile (ft_route.c) */
	}
}

/* Random access it planned meets [lo, hi): its LBT, the request, an
 * answer within a frame (as pt_win_rx.c keeps off it). */
static bool ra_meets(const struct onrp_mac *mac, uint64_t lo, uint64_t hi)
{
	const struct onrp_mac_pt_ra *ra = &mac->pt.ra;
	uint64_t gap = mac_radio_gap(mac);

	if (ra->job == MAC_RA_NONE || ra->need_plan || ra->wake == 0) {
		return ra->on_air || ra->rx_open;
	}
	return hi + gap > ra->tx_time - MAC_STF_GI_TICKS &&
	       lo < ra->tx_time + ONRP_PHY_FRAME_TICKS + gap;
}

bool mac_pt_xfer_next(const struct onrp_mac *mac, uint64_t earliest, uint32_t *f, uint64_t *lo)
{
	const struct onrp_mac_pt_xfer *x = &mac->pt.xfer;
	const struct onrp_mac_pt_assoc *as = &mac->pt.as;
	uint32_t g = mac_t2_guard(mac);
	/* From the frame `earliest` falls in: a late region (its DL part to
	 * subslot 40) leaves `earliest` in the next frame already (7.1c). */
	uint32_t k = ONRP_MAX(x->first, mac_pt_frame_of(mac, earliest));
	uint64_t clo, chi;
	bool cb = mac_pt_cb_window(mac, &clo, &chi);

	for (uint32_t i = 0; x->on && i < 8U; i++, k++) {
		uint64_t fs = mac_pt_frame_start(mac, k);
		uint64_t a = fs + x->ul * S - g, e = fs + (x->dl + x->dlen) * S + g;

		/* Its own slot takes a frame both have (both sides know it). */
		if ((as->alloc.valid && mac_alloc_in(&as->alloc, k)) || a <= earliest ||
		    (cb && e >= clo && a <= chi) || ra_meets(mac, a, e)) {
			continue;
		}
		if (mac->router_ft != NULL && (mac_ft_moving_meets(mac->router_ft, a, e) ||
					       !mac_ft_cell_free(mac->router_ft, a, e))) {
			continue; /* T3: its cell's beacons do not give way */
		}
		*f = k;
		*lo = a;
		return true;
	}
	return false;
}

void mac_pt_xfer_ran(struct onrp_mac *mac, bool sent, bool answered)
{
	struct onrp_mac_pt_xfer *x = &mac->pt.xfer;

	x->sent += sent;
	x->answered += sent && answered;
	if (!sent || answered) {
		x->miss = sent ? 0U : x->miss;
		return;
	}
	if (++x->miss >= MAC_XFER_MISS) {
		mac_pt_xfer_drop(mac, "its answers missed");
		x->stale = true;
	}
}
