// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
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
 * moves (ft_move.c, 4.5c) the old one too, with the new one in the answer
 * to each uplink (its SFN from that occurrence's frame); no DL occurrence
 * meanwhile. What the uplink brings: ft_data.c.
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
	 * request showed of its signal here (4.6, la.c). */
	mac_la_reset(&d->la, mac_sig_mcs(mac));
	mac_la_heard(&d->la, c->snr);
	mac_st(&d->cqi_pub, mac_la_cqi(&d->la));
	onrp_sec_rx_init(&d->rx);
	if (c->sec != ONRP_MAC_LINK_PLAIN) {
		/* The request's (HPC, SN): the child's later PDUs are newer. */
		onrp_sec_rx_sync(&d->rx, c->req_hpc, c->req_psn);
	}
	d->next_occ = mac_alloc_next(&c->alloc, frame + 1U);
	mac_ft_win_child(mac, c); /* its broadcast window, told (again), 7.1b */
	mac_ft_lms_recheck(mac); /* planned before this slot existed */
	mac_ft_resp_prepare(mac, c);
	mac_ft_arm(mac); /* its first occurrence may come before the next work */
}

uint32_t mac_ft_data_next(const struct onrp_mac *mac)
{
	uint32_t f = UINT32_MAX;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		if (c->used && c->alloc.valid && c->d.next_occ < f) {
			f = c->d.next_occ;
		}
		if (c->used && c->moving && c->d.old_occ < f) {
			f = c->d.old_occ;
		}
	}
	return f;
}

static bool alloc_in(const struct onrp_mac_alloc *a, uint32_t f)
{
	return mac_alloc_in(a, f) || (a->block == 0 && mac_alloc_in(a, f + 1U));
}

bool mac_ft_data_in(const struct onrp_mac *mac, uint32_t f)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		if (c->used && (alloc_in(&c->alloc, f) || (c->moving && alloc_in(&c->old, f)))) {
			return true;
		}
	}
	return false;
}

static void ul_window(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f, uint64_t now,
		      const struct onrp_mac_alloc *a)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft.fm;
	struct onrp_mac_child_data *d = &c->d;
	uint32_t early = mac_t2_early(mac, (uint32_t)fm->guard * ONRP_PHY_SUBSLOT_TICKS);
	uint64_t t = mac_ft_frame_time(mac, f) + mac_alloc_ul(fm, a) * S;
	int ix = mac_ft_child_ix(mac, c);

	if (d->ul_open || t - early < mac_earliest(mac, now, ONRP_PHY_OP_RX)) {
		mac->stats.data.late++;
		return;
	}

	const struct onrp_phy_rx rx = {
		.start_time = t - early,
		.handle = MAC_HANDLE(mac, MAC_H_FT_UL, ((++d->ul_seq & 0x7FFFFU) << 5) | (uint32_t)ix),
		.duration = early + a->part * ONRP_PHY_SUBSLOT_TICKS + mac_t2_guard(mac),
		.carrier = mac_ft_carrier(mac, f),
		.mode = ONRP_PHY_RX_SEMICONTINUOUS,
		.receiver_filter = onrp_phy_short_id(mac->env->phy),
	};

	/* The answer in the block's DL part, n + D + 1 of the UL the child
	 * aimed at (ft_resp.c); before the window, the responder reads it. */
	d->resp_at = t + ((uint64_t)a->part + fm->gap) * S;
	if (onrp_phy_rx(mac->env->phy, &rx) == 0) {
		d->ul_open = true;
		d->ul_frame = f;
		d->ul_old = a == &c->old;
	}
}

static void occurrence(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f, uint64_t now,
		       const struct onrp_mac_alloc *a)
{
	struct onrp_mac_child_data *d = &c->d;

	/* A release takes the DL part; the radio measures — in this frame,
	 * or in the one before, which a block 0 window reaches into early. */
	if (d->dl_busy == f || f == mac->ft.lms_frame ||
	    (a->block == 0 && mac->ft.lms_frame != UINT32_MAX && f == mac->ft.lms_frame + 1U)) {
		return;
	}
	/* A child that listens gets its DL at once instead (ft_ra.c). */
	if (!c->moving && !mac_ft_chmove_first(mac, c) && mac_alloc_listen(&c->alloc, f) &&
	    d->dl_state == MAC_DL_READY &&
	    !d->dlo_open && !c->lk.always_listen && mac_ft_dl_occasion(mac, c, f)) {
		return;
	}
	if (c->moving || mac->ft.mv_on || c->win == ONRP_MAC_WIN_ADD ||
	    c->win == ONRP_MAC_WIN_END) {
		/* The answer names its new slot from here (4.5c), the cell's
		 * next channel and the time to it (F1), the broadcast window's
		 * first frame or its end (7.1b). */
		d->move_ref = f;
		mac_ft_resp_prepare(mac, c);
	}
	ul_window(mac, c, f, now, a);
}

void mac_ft_data_due(struct onrp_mac *mac, uint64_t now, uint32_t f)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft.child[i];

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
}
