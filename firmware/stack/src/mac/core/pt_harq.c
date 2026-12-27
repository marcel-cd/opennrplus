// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: HARQ on its allocation, keep-alive and loss (TS 103
 * 636-4 5.5, 5.8.7; doc/stack/mac.org "Data on the allocation").
 *
 *  - UL TB on process 0 (impl.: one per occurrence): header by link
 *    state (dpdu.c; the Resynchronizing HPC until the FT acknowledged
 *    it, HPC = the higher of ours and the FT's last + 1, 5.9.1.3), a
 *    Keep alive IE when KeepAlivePeriod (UL_PERIOD) ran out and no SDU
 *    goes, the head of the queue. NDI toggled per TB, RV 0, 2, 3, 1;
 *    format 6 feedback: the next with RV 0 (5.5.2).
 *  - The answer: ACK -> the TB is done (its SDU delivered); NACK -> the
 *    next RV, given up after harq.max_retx retransmissions. A DL from
 *    the FT without feedback for us: it did not receive our UL part (a
 *    DL occurrence, ft_dl.c) — the same TB again, not counted. Nothing:
 *    a missing response, as a NACK; when the FT counts as gone, and what
 *    the node sends until then: pt_loss.c.
 *  - KeepAlivePeriod restarts with every UL the FT answered (5.8.7).
 *  - The DL side: pt_dl.c.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

static struct onrp_mac_sdu_q *q_head(struct onrp_mac_pt_data *d)
{
	struct onrp_mac_sdu_q *best = NULL;

	for (unsigned int i = 0; i < ONRP_MAC_UL_QUEUE; i++) {
		if (d->q[i].used && (best == NULL || (int32_t)(d->q[i].handle - best->handle) < 0)) {
			best = &d->q[i];
		}
	}
	return best;
}

/* 5.8.7: KeepAlivePeriod ran out by the occurrence of frame f (counted
 * in the FT's frames, so drift does not move it an occurrence on). */
static bool ka_due(const struct onrp_mac_pt_data *d, uint32_t f)
{
	return (int32_t)(f - d->ka_frame) >= 0;
}

bool mac_pt_ul_wanted(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_pt_data *d = &mac->pt->d;
	bool queued = false;

	for (unsigned int i = 0; i < ONRP_MAC_UL_QUEUE && !d->held && !mac_pt_in_doubt(mac); i++) {
		queued |= d->q[i].used; /* not while its FT has no room (H1) */
	}
	return d->tb || queued || d->fb_pending || d->resync || d->release || ka_due(d, f) ||
	       d->missed != 0U ||
	       d->hello || /* a new slot: heard there at once */
	       d->hint || /* a beacon says something else: is it so? (S1) */
	       mac->pt->ask_pending || /* "route for me" to pass on */
	       d->mem_told != mac->pt->mem_full; /* our memory, full or free again (H1) */
}

static void tb_end(struct onrp_mac *mac, enum mac_data_end end);

bool mac_pt_data_release(struct onrp_mac *mac, uint8_t cause)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;

	if (!as->alloc.valid || (mac_sec_on(mac) && !mac_keys_ready(mac))) {
		return false;
	}
	if (d->tb && !d->tb_rel) {
		tb_end(mac, MAC_DATA_FLUSHED); /* 5.8.6: the buffers go with it */
	}
	d->release = true;
	d->rel_cause = cause;
	return true;
}

/* A new UL TB filling n subslots: its part, or what the door takes. */
static int ul_build(struct onrp_mac *mac, uint32_t f, uint8_t n)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	struct onrp_mac_pt_data *d = &mac->pt->d;
	struct onrp_mac_sdu_q *e = d->release || d->held || mac_pt_in_doubt(mac) ? NULL : q_head(d);
	bool resync = mac_sec_on(mac) && !d->release && (d->resync || !d->link);
	uint8_t hdr = d->release && mac_sec_on(mac) ? MAC_DH_ONE_TIME
			: resync                    ? MAC_DH_RESYNC
						    : MAC_DH_DATA;

	if (resync) {
		/* "increase the HPC at least by one from the previously used
		 * value" — above the FT's too, so it can adopt it. None above
		 * the last HPC: the counter is at its end then (sec.h). */
		(void)onrp_sec_tx_adopt(&as->tx, d->rx.hpc); /* only forward */
		(void)onrp_sec_tx_bump_hpc(&as->tx);
	}
	/* Link adaptation: a new block takes the link's MCS now — or the lowest that
	 * still carries an SDU sized for more (la.c). */
	uint8_t ceil = (uint8_t)ONRP_MAX(mac->par.mcs, mac_sig_mcs(mac));
	uint8_t mcs = mac_la_pick(&d->la, mac_la_floor(mac, false, n, ceil), ceil);

	if (e != NULL) {
		mcs = mac_la_fit(mac, mcs, hdr, false, n, e->len);
	}
	int room = mac_dpdu_room(mac, mcs, hdr, false, n);
	/* "Route for me" to pass on: beside the SDU if both fit, else
	 * in the next TB; not in a release. */
	bool ask = mac->pt->ask_pending && !d->release &&
		   (e == NULL || e->len + MAC_ASK_IE_LEN <= (size_t)room);

	if (e != NULL && e->len > room) {
		e = NULL; /* in the next TB, on the link HPC */
	}

	const struct mac_dpdu_tx in = {
		.hdr = hdr,
		.mcs = mcs,
		.peer = mac->pt->ft.long_id,
		.release = d->release,
		.rel_cause = d->rel_cause,
		.keepalive = e == NULL && !d->release &&
			     (ka_due(d, f) || d->hello || d->hint || d->missed != 0U),
		.mem_full = mac->pt->mem_full && !d->release, /* H1, to the parent */
		.ask = ask ? &mac->pt->ask : NULL,
		.sdu = e != NULL ? e->sdu : NULL,
		.sdu_len = e != NULL ? e->len : 0U,
		.subslots = n,
	};
	int len = mac_dpdu_build(mac, &as->tx, &in, d->tb_buf, sizeof(d->tb_buf), &d->tb_sn,
				 &d->tb_hpc);

	if (len < 0) {
		mac_log(mac, ONRP_MAC_LOG_ERR, "PT: UL build failed (%d)", len);
		return len;
	}
	if (in.ask != NULL) {
		mac->pt->ask_pending = false; /* once: the asker asks again */
		mac->stats.asks_passed++;
	}
	d->tb = true;
	d->tb_mcs = mcs;
	d->tb_len = (uint16_t)len;
	d->tb_q = e != NULL ? (uint8_t)(e - d->q) : MAC_NO_IX;
	d->tb_resync = resync;
	d->tb_mem = in.mem_full;
	d->tb_ka = in.keepalive;
	d->hello = false;
	d->tb_rel = d->release;
	d->ndi ^= 1U; /* a new TB on the process (5.5.1) */
	d->rv_ix = 0;
	d->rv_zero = false;
	return len;
}

int mac_pt_ul_tb(struct onrp_mac *mac, uint32_t f, struct onrp_phy_harq *h)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	if (!d->tb && ul_build(mac, f, mac->pt->as.len) < 0) {
		return -EINVAL;
	}
	*h = (struct onrp_phy_harq){
		.process = MAC_UL_PROCESS, .ndi = d->ndi, .rv = d->rv_zero ? 0U : mac_rv(d->rv_ix)};
	return d->tb_len;
}

int mac_pt_ul_tb_ra(struct onrp_mac *mac, uint32_t f, uint8_t n)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	if (!d->tb && ul_build(mac, f, n) < 0) {
		return -EINVAL;
	}
	return d->tb_len;
}

/* The TB is done; its SDU delivered, given up or flushed. */
static void tb_end(struct onrp_mac *mac, enum mac_data_end end)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	if (d->tb_q != MAC_NO_IX) {
		struct onrp_mac_sdu_q *e = &d->q[d->tb_q];

		e->used = false;
		mac_data_ind_tx(mac, e->peer, e->handle, end, (uint8_t)(d->rv_ix + 1U));
	}
	if (end != MAC_DATA_FLUSHED) {
		/* Link adaptation: delivered at its first transmission, or not. */
		mac_la_result(&d->la, end == MAC_DATA_DELIVERED && d->rv_ix == 0U);
		/* Given up: one more than it took (impl.). */
		mac_pt_link_count(mac, d->rv_ix + 1U + (end == MAC_DATA_GIVEN_UP ? 1U : 0U));
	}
	d->tb = false;
	d->tb_q = MAC_NO_IX;
}

void mac_pt_ul_acked(struct onrp_mac *mac, uint32_t f)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	mac->stats.data.acked++;
	if (d->tb_resync) {
		/* The FT took our HPC for both directions (Table 6.4.3.1-2). */
		d->link = true;
		d->resync = false;
		onrp_sec_rx_expect(&d->rx, d->tb_hpc);
		mac_log(mac, ONRP_MAC_LOG_INF, "PT: link HPC with 0x%08x set up (HPC %u)",
			(unsigned int)mac->pt->ft.long_id, (unsigned int)d->tb_hpc);
	}
	d->mem_told = d->tb_mem; /* the FT read it */
	tb_end(mac, MAC_DATA_DELIVERED);
	d->ka_frame = f + mac_ul_period_frames(mac); /* answered (5.8.7) */
}

/* NACK, or no answer at all: the next RV, or given up. */
void mac_pt_ul_nacked(struct onrp_mac *mac, bool rv0)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	d->rv_ix++;
	d->rv_zero = rv0;
	if (d->rv_ix > mac->cfg.harq.max_retx) {
		mac->stats.data.failed++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: UL TB lost after %u transmissions", d->rv_ix);
		tb_end(mac, MAC_DATA_GIVEN_UP);
	}
}

void mac_pt_ul_done(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;
	bool gone;

	if (d->occ_fb || d->occ_heard) {
		return; /* answered; or a DL occurrence: the same TB again */
	}
	if (d->occ_x) {
		/* Its transfer slot: the parent may have used the frame
		 * for its own work — the TB again as it was (a duplicate if it
		 * was heard, 5.5.2), no failure of the link (its MCS, its cost,
		 * loss). Its feedback is not repeated: the parent sends its TB
		 * again instead (ft_dl.c). */
		return;
	}
	mac->stats.data.miss++;
	gone = mac_pt_loss_missed(mac, now);
	if (!mac_pt_in_doubt(mac)) {
		mac_pt_ul_nacked(mac, false);
	} /* else the same TB again: the link is in doubt, not the block */
	if (gone) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: %u responses of 0x%08x missing: lost", d->missed,
			(unsigned int)mac->pt->ft.long_id);
		mac_pt_sync_lost(mac, d->missed, now);
	}
}
