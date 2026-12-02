// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: HARQ on its allocation, keep-alive and loss (TS 103
 * 636-4 5.5, 5.8.7; doc/stack/mac.md "Data on the allocation").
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
 *    a missing response, as a NACK; loss.max_missed of them in a row ->
 *    the FT is gone: sync lost, search, associate again.
 *  - KeepAlivePeriod restarts with every UL the FT answered (5.8.7).
 *  - DL TB (format 000): feedback ACK if the payload passed and the PDU
 *    opened (or it is a duplicate: NDI and MAC SN of the TB accepted
 *    last), else NACK, in the next UL. The PDU: T2 correction (pt_t2.c), SDU,
 *    Association Release, HPC request (-> resync).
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
	const struct onrp_mac_pt_data *d = &mac->pt.d;
	bool queued = false;

	for (unsigned int i = 0; i < ONRP_MAC_UL_QUEUE; i++) {
		queued |= d->q[i].used;
	}
	return d->tb || queued || d->fb_pending || d->resync || d->release || ka_due(d, f);
}

static void tb_end(struct onrp_mac *mac, enum mac_data_end end);

bool mac_pt_data_release(struct onrp_mac *mac, uint8_t cause)
{
	struct onrp_mac_pt_data *d = &mac->pt.d;
	const struct onrp_mac_pt_assoc *as = &mac->pt.as;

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
	struct onrp_mac_pt_assoc *as = &mac->pt.as;
	struct onrp_mac_pt_data *d = &mac->pt.d;
	struct onrp_mac_sdu_q *e = d->release ? NULL : q_head(d);
	bool resync = mac_sec_on(mac) && !d->release && (d->resync || !d->link);
	uint8_t hdr = d->release && mac_sec_on(mac) ? MAC_DH_ONE_TIME
			: resync                    ? MAC_DH_RESYNC
						    : MAC_DH_DATA;

	if (resync) {
		/* "increase the HPC at least by one from the previously used
		 * value" — above the FT's too, so it can adopt it. */
		(void)onrp_sec_tx_adopt(&as->tx, ONRP_MAX(as->tx.hpc, d->rx.hpc) + 1U);
	}
	if (e != NULL && e->len > mac_dpdu_room(mac, hdr, false, n)) {
		e = NULL; /* in the next TB, on the link HPC */
	}

	const struct mac_dpdu_tx in = {
		.hdr = hdr,
		.peer = mac->pt.ft.long_id,
		.release = d->release,
		.rel_cause = d->rel_cause,
		.keepalive = e == NULL && !d->release && ka_due(d, f),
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
	d->tb = true;
	d->tb_len = (uint16_t)len;
	d->tb_q = e != NULL ? (uint8_t)(e - d->q) : MAC_NO_IX;
	d->tb_resync = resync;
	d->tb_ka = in.keepalive;
	d->tb_rel = d->release;
	d->ndi ^= 1U; /* a new TB on the process (5.5.1) */
	d->rv_ix = 0;
	d->rv_zero = false;
	return len;
}

int mac_pt_ul_tb(struct onrp_mac *mac, uint32_t f, struct onrp_phy_harq *h)
{
	struct onrp_mac_pt_data *d = &mac->pt.d;

	if (!d->tb && ul_build(mac, f, mac->pt.as.len) < 0) {
		return -EINVAL;
	}
	*h = (struct onrp_phy_harq){
		.process = MAC_UL_PROCESS, .ndi = d->ndi, .rv = d->rv_zero ? 0U : mac_rv(d->rv_ix)};
	return d->tb_len;
}

int mac_pt_ul_tb_ra(struct onrp_mac *mac, uint32_t f, uint8_t n)
{
	struct onrp_mac_pt_data *d = &mac->pt.d;

	if (!d->tb && ul_build(mac, f, n) < 0) {
		return -EINVAL;
	}
	return d->tb_len;
}

/* The TB is done; its SDU delivered, given up or flushed. */
static void tb_end(struct onrp_mac *mac, enum mac_data_end end)
{
	struct onrp_mac_pt_data *d = &mac->pt.d;

	if (d->tb_q != MAC_NO_IX) {
		struct onrp_mac_sdu_q *e = &d->q[d->tb_q];

		e->used = false;
		mac_data_ind_tx(mac, e->peer, e->handle, end, (uint8_t)(d->rv_ix + 1U));
	}
	d->tb = false;
	d->tb_q = MAC_NO_IX;
}

void mac_pt_ul_acked(struct onrp_mac *mac, uint32_t f)
{
	struct onrp_mac_pt_data *d = &mac->pt.d;

	mac->stats.data.acked++;
	if (d->tb_resync) {
		/* The FT took our HPC for both directions (Table 6.4.3.1-2). */
		d->link = true;
		d->resync = false;
		onrp_sec_rx_expect(&d->rx, d->tb_hpc);
		mac_log(mac, ONRP_MAC_LOG_INF, "PT: link HPC with 0x%08x set up (HPC %u)",
			(unsigned int)mac->pt.ft.long_id, (unsigned int)d->tb_hpc);
	}
	tb_end(mac, MAC_DATA_DELIVERED);
	d->ka_frame = f + mac_ul_period_frames(mac); /* answered (5.8.7) */
}

/* NACK, or no answer at all: the next RV, or given up. */
void mac_pt_ul_nacked(struct onrp_mac *mac, bool rv0)
{
	struct onrp_mac_pt_data *d = &mac->pt.d;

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
	struct onrp_mac_pt_data *d = &mac->pt.d;

	if (d->occ_fb || d->occ_heard) {
		return; /* answered; or a DL occurrence: the same TB again */
	}
	mac->stats.data.miss++;
	d->missed++;
	mac_pt_ul_nacked(mac, false);
	if (d->missed >= mac->cfg.loss.max_missed) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: %u responses of 0x%08x missing: lost", d->missed,
			(unsigned int)mac->pt.ft.long_id);
		mac_pt_sync_lost(mac, d->missed, now);
	}
}

int mac_pt_dl_open(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx, uint64_t now,
		   bool *sdu)
{
	struct onrp_mac_pt_data *d = &mac->pt.d;
	struct mac_dpdu_rx dp;
	int err = mac_dpdu_open(mac, &d->rx, mac->pt.ft.long_id, !mac_sec_on(mac), rx->data,
				rx->len, &dp);

	*sdu = false;
	if (mac_harq_dup(&d->dl_rx, &rx->plcf, err, &dp)) {
		mac->stats.data.dup++;
		return MAC_DL_DUP;
	}
	if (err == -EALREADY) {
		mac->stats.replay++;
		/* Off the allocation (format 001, 4.7): our feedback got lost,
		 * it sent the TB again; we have it. */
		return rx->plcf.format == ONRP_PHY_FMT_NO_HARQ ? MAC_DL_DUP : 0;
	}
	if (err) {
		mac->stats.sec_err += err != -ENOMSG;
		mac->stats.rx_bad += err == -ENOMSG;
		d->resync = mac_sec_on(mac); /* we initiate the link HPC (again) */
		return 0;
	}
	if (dp.secured) {
		onrp_sec_rx_accept(&d->rx, dp.hpc, dp.hdr.sn);
	}
	mac_harq_took(&d->dl_rx, &rx->plcf, dp.hdr.sn);
	mac->stats.rx++;
	if (dp.has_iv && dp.iv_type == ONRP_MAC_IV_ONE_TIME_HPC_REQ) {
		d->resync = true; /* the FT lost our HPC (5.9.1.3) */
	}
	if (dp.has_t2) {
		mac_pt_t2_apply(mac, &dp.t2, now);
	}
	if (dp.sdu != NULL) {
		mac->stats.data.rx++;
		*sdu = true;
		mac_data_ind_rx(mac, mac->pt.ft.long_id, mac->pt.ft.short_id, mac->pledge, rx, &dp);
	}
	if (dp.has_rel) {
		mac_pt_assoc_released(mac, dp.rel_cause, now);
	}
	return MAC_DL_OPENED;
}

void mac_pt_dl_rx(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_pt_data *d = &mac->pt.d;
	const struct onrp_phy_rx_info *rx = &evt->rx;
	const struct onrp_phy_fb *fb = &rx->plcf.fb;
	const struct onrp_phy_harq *h = &rx->plcf.harq;
	bool ok = evt->type == ONRP_PHY_EVT_RX;
	uint64_t now = evt->time;

	if (!ok && evt->rx_err != ONRP_PHY_RX_ERR_PAYLOAD) {
		mac->stats.rx_err++;
		return;
	}
	if (rx->plcf.transmitter_id != mac->pt.ft.short_id) {
		return;
	}
	mac->stats.rx_err += !ok;
	d->occ_heard = true;
	d->missed = 0;

	bool tb = rx->plcf.format == ONRP_PHY_FMT_HARQ;
	bool mine = d->occ_ul &&
		    (fb->format == ONRP_PHY_FB_FORMAT_1 || fb->format == ONRP_PHY_FB_FORMAT_6) &&
		    ONRP_PHY_FB1_PROCESS(fb->info) == MAC_UL_PROCESS;
	/* Content first: an ACK of our Resynchronizing HPC changes the
	 * counter this PDU was sealed against. */
	bool sdu;
	int got = ok ? mac_pt_dl_open(mac, rx, now, &sdu) : 0;

	if (mac->pt.as.state != ONRP_MAC_ASSOC_DONE) {
		return; /* released by it */
	}
	if (tb) {
		/* ACK: opened, or a duplicate of one we have (5.5.2). */
		d->fb_pending = true;
		d->fb_process = h->process;
		d->fb_ack = got != 0;
	}
	if (!mine) {
		return;
	}
	d->occ_fb = true;
	mac->stats.data.resp++;
	if (fb->format == ONRP_PHY_FB_FORMAT_1 && ONRP_PHY_FB1_ACK(fb->info)) {
		mac_pt_ul_acked(mac, d->occ_frame);
		return;
	}
	mac->stats.data.nacked++;
	d->ka_frame = d->occ_frame + mac_ul_period_frames(mac); /* answered (5.8.7) */
	mac_pt_ul_nacked(mac, fb->format == ONRP_PHY_FB_FORMAT_6);
}
