// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: a DL TB from its FT (TS 103 636-4 5.5; doc/stack/mac.org
 * "Data on the allocation"). Feedback ACK if the payload passed and the
 * PDU opened (or it is a duplicate: NDI and MAC SN of the TB accepted
 * last), else NACK, in the next UL. The PDU: T2 correction (pt_t2.c),
 * the route IE (pt_route.c), SDU, Association Release, HPC
 * request (-> resync), the broadcast window and its end (pt_win.c).
 * The UL side: pt_harq.c.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

int mac_pt_dl_open(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx, uint64_t now,
		   bool *sdu)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;
	struct mac_dpdu_rx dp;
	int err = mac_dpdu_open(mac, &d->rx, mac->pt->ft.long_id, !mac_sec_on(mac), rx->data,
				rx->len, &dp);

	*sdu = false;
	if (mac_harq_dup(&d->dl_rx, &rx->plcf, err, &dp)) {
		mac->stats.data.dup++;
		return MAC_DL_DUP;
	}
	if (err == -EALREADY) {
		mac->stats.replay++;
		/* Off the allocation (format 001): our feedback got lost,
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
	if (dp.has_route) {
		mac_pt_route_ie(mac, &dp.route_ie); /* E1 */
	}
	if (dp.has_route_info && dp.route_info.sink_addr != 0U) {
		/* Its parent's CDD number in an answer: the one place a node
		 * learns it from (C1: not from a beacon). */
		mac->pt->ft.route_sink = dp.route_info.sink_addr;
		mac->pt->ft.app_seq = dp.route_info.app_seq;
	}
	if (dp.has_cb) {
		mac_pt_chmove_take(mac, &dp.cb, rx->stf_time); /* F1: its cell changes the channel */
	}
	/* Add 0 replaces every allocation (6.4.3.3): the window's end and the
	 * transfer slot's are one IE. */
	bool ended_w = dp.has_alloc && mac_pt_win_end(mac, &dp.alloc);
	bool ended = (dp.has_alloc && mac_pt_xfer_end(mac, &dp.alloc)) || ended_w;

	/* A new slot — also in the end of the transfer slot. */
	if (dp.has_alloc && (!ended || !mac_pt_own_slot(mac, &dp.alloc))) {
		mac_pt_alloc_moved(mac, &dp.alloc, mac_pt_frame_of(mac, rx->stf_time), now);
	}
	if (dp.has_win) {
		mac_pt_win_take(mac, &dp.win, mac_pt_frame_of(mac, rx->stf_time), now);
	}
	if (dp.has_xfer) {
		mac_pt_xfer_take(mac, &dp.xfer, mac_pt_frame_of(mac, rx->stf_time), now);
	}
	/* A TB with the window's or the slot's IE alone wants its feedback too. */
	*sdu = dp.has_win || dp.has_xfer || ended;
	if (d->held != dp.mem_full) {
		/* H1: its SDUs wait while the FT's answers say "memory full". */
		d->held = dp.mem_full;
		mac_log(mac, ONRP_MAC_LOG_INF, "PT: 0x%08x %s", (unsigned int)mac->pt->ft.long_id,
			d->held ? "has no room: SDUs wait" : "has room again");
	}
	if (dp.sdu != NULL) {
		mac->stats.data.rx++;
		*sdu = true;
		mac_data_ind_rx(mac, mac->pt->ft.long_id, mac->pt->ft.short_id, mac->pledge, rx, &dp);
	}
	if (dp.has_rel) {
		mac_pt_assoc_released(mac, dp.rel_cause, now);
	}
	return MAC_DL_OPENED;
}

void mac_pt_dl_rx(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;
	const struct onrp_phy_rx_info *rx = &evt->rx;
	const struct onrp_phy_fb *fb = &rx->plcf.fb;
	const struct onrp_phy_harq *h = &rx->plcf.harq;
	bool ok = evt->type == ONRP_PHY_EVT_RX;
	uint64_t now = evt->time;

	if (!ok && evt->rx_err != ONRP_PHY_RX_ERR_PAYLOAD) {
		mac->stats.rx_err++;
		return;
	}
	if (rx->plcf.transmitter_id != mac->pt->ft.short_id) {
		return;
	}
	mac->stats.rx_err += !ok;
	d->occ_heard = true;
	d->missed = 0;
	/* Link adaptation: its signal here (for our CQI); in its feedback, what it can
	 * take from us. */
	mac_la_heard(&d->la, rx->snr);
	if (fb->format == ONRP_PHY_FB_FORMAT_1 || fb->format == ONRP_PHY_FB_FORMAT_6) {
		mac_la_fb(&d->la, ONRP_PHY_FB1_CQI(fb->info));
	}

	bool tb = rx->plcf.format == ONRP_PHY_FMT_HARQ;
	bool mine = d->occ_ul &&
		    (fb->format == ONRP_PHY_FB_FORMAT_1 || fb->format == ONRP_PHY_FB_FORMAT_6) &&
		    ONRP_PHY_FB1_PROCESS(fb->info) == MAC_UL_PROCESS;
	/* Content first: an ACK of our Resynchronizing HPC changes the
	 * counter this PDU was sealed against. */
	bool sdu;
	int got = ok ? mac_pt_dl_open(mac, rx, now, &sdu) : 0;

	mac_harq_first(&d->dl_rx, rx, ok); /* what a block of the FT's took (data_wait.c) */

	if (mac->pt->as.state != ONRP_MAC_ASSOC_DONE) {
		return; /* released by it */
	}
	if (tb) {
		/* ACK: opened, or a duplicate of one we have (5.5.2). */
		d->fb_pending = true;
		d->fb_process = h->process;
		d->fb_ack = got != 0;
		mac->pt->xfer.got += got == MAC_DL_OPENED && h->process != MAC_DL_PROCESS;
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
