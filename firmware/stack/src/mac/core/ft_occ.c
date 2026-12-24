// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: its children's occurrences (TS 103 636-4 5.4.3; doc/
 * stack/mac.md "Data on the allocation"). Every occurrence: a
 * semi-continuous RX over the child's UL part (a HARQ uplink: format 000
 * is not received in continuous RX), opened t2.guard_us early as far as
 * the radio's gap after the previous block's DL allows, t2.guard_us
 * longer. The answer goes through the HARQ responder (ft_resp.c). Except:
 * a listen occurrence with a DL TB ready is a DL occurrence (ft_dl.c); a
 * release takes the DL part of its occurrence (ft_utx.c). While its slot
 * moves (ft_move.c) the old one too, with the new one in the answer
 * to each uplink (its SFN from that occurrence's frame); no DL occurrence
 * meanwhile. What the uplink brings: ft_data.c. A transfer slot
 * (ft_xfer.c): an occurrence in every frame its slot does not take and
 * the FT's own work leaves free — the same UL window and answer.
 */

#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

void mac_ft_data_begin(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t frame)
{
	struct onrp_mac_child_data *d = &c->d;

	mac_ft_resp_withdraw(c);
	mac_ft_dl_flush(mac, c); /* 5.8.6: a new association, no old buffers */
	memset(d, 0, sizeof(*d));
	d->dl_ix = MAC_NO_IX;
	d->dl_busy = UINT32_MAX;
	/* A new link: its data from the signalling MCS up, with what its
	 * request showed of its signal here (la.c). */
	mac_la_reset(&d->la, mac_sig_mcs(mac));
	mac_la_heard(&d->la, c->snr);
	mac_st(&d->cqi_pub, mac_la_cqi(&d->la));
	onrp_sec_rx_init(&d->rx);
	if (c->sec != ONRP_MAC_LINK_PLAIN) {
		/* The request's (HPC, SN): the child's later PDUs are newer. */
		onrp_sec_rx_sync(&d->rx, c->req_hpc, c->req_psn);
	}
	mac_ft_word_begin(mac, c);
	d->next_occ = mac_alloc_next(&c->alloc, frame + 1U);
	mac_ft_win_child(mac, c); /* its broadcast window, told (again) */
	mac_ft_xfer_child(mac, c); /* its transfer slot anew */
	mac_ft_lms_recheck(mac); /* planned before this slot existed */
	mac_ft_resp_prepare(mac, c);
	mac_ft_arm(mac); /* its first occurrence may come before the next work */
}

uint32_t mac_ft_data_next(const struct onrp_mac *mac)
{
	uint32_t f = UINT32_MAX;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (c->used && c->alloc.valid && c->d.next_occ < f) {
			f = c->d.next_occ;
		}
		if (c->used && c->moving && c->d.old_occ < f) {
			f = c->d.old_occ;
		}
	}
	return ONRP_MIN(f, mac_ft_xfer_next(mac));
}

static bool alloc_in(const struct onrp_mac_alloc *a, uint32_t f)
{
	return mac_alloc_in(a, f) || (a->block == 0 && mac_alloc_in(a, f + 1U));
}

bool mac_ft_data_in(const struct onrp_mac *mac, uint32_t f)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (c->used && (alloc_in(&c->alloc, f) || (c->moving && alloc_in(&c->old, f)))) {
			return true;
		}
	}
	return false;
}

/* Which UL window: the child's slot, its old one, its transfer
 * slot. */
enum { UL_SLOT, UL_OLD, UL_XFER };

static void ul_window(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f, uint64_t now,
		      uint8_t ul, uint8_t len, uint8_t kind)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	struct onrp_mac_child_data *d = &c->d;
	uint32_t early = mac_t2_early(mac, (uint32_t)fm->guard * ONRP_PHY_SUBSLOT_TICKS);
	uint64_t t = mac_ft_frame_time(mac, f) + ul * S;
	int ix = mac_ft_child_ix(mac, c);

	if (d->ul_open || t - early < mac_earliest(mac, now, ONRP_PHY_OP_RX)) {
		mac->stats.data.late++;
		return;
	}

	const struct onrp_phy_rx rx = {
		.start_time = t - early,
		.handle = MAC_HANDLE(mac, MAC_H_FT_UL, ((++d->ul_seq & 0x7FFFFU) << 5) | (uint32_t)ix),
		.duration = early + len * ONRP_PHY_SUBSLOT_TICKS + mac_t2_guard(mac),
		.carrier = mac_ft_carrier(mac, f),
		.mode = ONRP_PHY_RX_SEMICONTINUOUS,
		.receiver_filter = onrp_phy_short_id(mac->env->phy),
	};

	/* The answer in the block's DL part, n + D + 1 of the UL the child
	 * aimed at (ft_resp.c); before the window, the responder reads it. */
	d->resp_at = t + ((uint64_t)len + fm->gap) * S;
	d->ul_x = kind == UL_XFER; /* before the window: the responder reads it */
	if (onrp_phy_rx(mac->env->phy, &rx) == 0) {
		d->ul_open = true;
		d->ul_frame = f;
		d->ul_old = kind == UL_OLD;
	}
}

/* The answer to the uplink expected in frame f, built again if it says
 * something of now: the child's new slot, the cell's next channel and the
 * time to it (F1), the broadcast window's first frame or its end — their
 * IEs count from f — or what it says of the cell is no longer so (S1). */
static void answer_refresh(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f)
{
	if (c->moving || mac->ft->mv_on || mac_ft_win_pending(c) || mac_ft_word_stale(mac, c)) {
		c->d.move_ref = f;
		mac_ft_resp_prepare(mac, c);
	}
}

static void occurrence(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f, uint64_t now,
		       const struct onrp_mac_alloc *a)
{
	struct onrp_mac_child_data *d = &c->d;

	/* A release takes the DL part; the radio measures — in this frame,
	 * or in the one before, which a block 0 window reaches into early. */
	if (d->dl_busy == f || f == mac->ft->lms_frame ||
	    (a->block == 0 && mac->ft->lms_frame != UINT32_MAX && f == mac->ft->lms_frame + 1U)) {
		return;
	}
	/* A child that listens gets its DL at once instead (ft_ra.c); one
	 * that knows its transfer slot gets it there, in the answer to an
	 * uplink: its own slot's occurrence it may skip (T3 c) and not listen
	 *. */
	if (!c->moving && !mac_ft_chmove_first(mac, c) && mac_alloc_listen(&c->alloc, f) &&
	    c->xfer != ONRP_MAC_XFER_TOLD &&
	    d->dl_state == MAC_DL_READY &&
	    !d->dlo_open && !c->lk.always_listen && mac_ft_dl_occasion(mac, c, f)) {
		return;
	}
	answer_refresh(mac, c, f);
	ul_window(mac, c, f, now, mac_alloc_ul(&mac->ft->fm, a), a->part,
		  a == &c->old ? UL_OLD : UL_SLOT);
}

void mac_ft_data_due(struct onrp_mac *mac, uint64_t now, uint32_t f)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft->child[i];

		if (!c->used || !c->alloc.valid) {
			continue;
		}
		while (c->d.next_occ < f) { /* the core ran late */
			c->d.next_occ = mac_alloc_next(&c->alloc, c->d.next_occ + 1U);
			mac->stats.data.late++;
		}
		if (c->d.next_occ == f) {
			c->d.next_occ = mac_alloc_next(&c->alloc, f + 1U);
			occurrence(mac, c, f, now, &c->alloc);
		}
		if (c->moving && c->d.old_occ <= f) {
			bool due = c->d.old_occ == f;

			c->d.old_occ = mac_alloc_next(&c->old, f + 1U);
			if (due) {
				occurrence(mac, c, f, now, &c->old);
			}
		}
	}
	mac_ft_xfer_due(mac, now, f);
}

uint32_t mac_ft_xfer_next(const struct onrp_mac *mac)
{
	uint32_t f = UINT32_MAX;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (mac_ft_xfer_on(c)) {
			f = ONRP_MIN(f, ONRP_MAX(c->d.x_occ, c->xa.first));
		}
	}
	return f;
}

/* Frame f is the transfer slot's: not the child's own slot's (both sides
 * skip it there) nor taken by the FT's other work in its block. */
static bool x_free(const struct onrp_mac *mac, const struct onrp_mac_child *c, uint32_t f)
{
	const struct onrp_mac_ft_state *ft = mac->ft;
	uint64_t span = ft->xg.span;
	uint64_t wide = span | span << 1 | span >> 1;

	/* A door frame: the door's RX with its guard, the response block —
	 * a subslot either side (the door's RX ends an RX guard late). */
	if (mac_alloc_in(&c->alloc, f) || (c->moving && mac_alloc_in(&c->old, f)) ||
	    (mac_ft_door_frame(mac, f) && (wide & mac_fmap_door_mask(&ft->fm)) != 0U) ||
	    mac_ft_beacon_in(mac, f) || /* the response block's answers, a beacon (impl.) */
	    f == ft->lms_frame || (ft->xg.ul == 0 && ft->lms_frame != UINT32_MAX &&
				   f == ft->lms_frame + 1U) ||
	    (ft->rescan && f - ft->scan_frame < ft->scan_run) || mac_ft_resv_hit(mac, f, wide) ||
	    (mac_ft_win_tx_in(mac, f) && (mac_ft_win_mask(mac, f) & wide) != 0U)) {
		return false;
	}
	for (unsigned int i = 0; i < ONRP_MAC_FT_TX_SLOTS; i++) {
		if (ft->utx[i].busy && ft->utx[i].frame == f && (ft->utx[i].span & wide) != 0U) {
			return false; /* planned before the slot was */
		}
	}
	return true;
}

void mac_ft_xfer_due(struct onrp_mac *mac, uint64_t now, uint32_t f)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft->child[i];
		struct onrp_mac_child_data *d = &c->d;
		bool due;

		if (!mac_ft_xfer_on(c) || d->x_occ > f) {
			continue;
		}
		due = d->x_occ == f || f == c->xa.first;
		d->x_occ = f + 1U;
		if (!due || f < c->xa.first) {
			continue;
		}
		if (!x_free(mac, c, f)) {
			/* Its uplink there goes unheard: a DL TB's feedback with it —
			 * once it knows the slot (told): before, it never sends there. */
			d->dl_skip |= c->xfer != ONRP_MAC_XFER_ADD && d->dl_state == MAC_DL_SENT &&
				      !mac_alloc_in(&c->alloc, f) && !mac_alloc_in(&c->old, f);
			continue;
		}
		answer_refresh(mac, c, f);
		ul_window(mac, c, f, now, mac->ft->xg.ul, mac->ft->xg.ulen, UL_XFER);
	}
}
