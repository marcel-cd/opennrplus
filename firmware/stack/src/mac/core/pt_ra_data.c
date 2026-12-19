// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: its uplink by random access (TS 103 636-4
 * 5.3) when the FT gave its link no allocation (Repetition 0). Every UL
 * TB then goes this way — an SDU, a retransmission, feedback for the
 * FT's DL TB, the Resynchronizing HPC, the keep-alive.
 *
 *  - The TB as on the allocation (pt_harq.c: header by link state, NDI
 *    and RV unused), PLCF type 2 format 001 (the FT's door RX is
 *    continuous), with the feedback for the FT's DL TB in its header;
 *    as long as what the door takes: half of its length, at most the
 *    link's length and MAX RACH Length (impl.: room for start positions).
 *  - Sent by the random access procedure (pt_ra.c: backoff, LBT, the
 *    response window from n + D + 1). A PDU of the FT in the window is
 *    the answer: the TB is delivered (5.3.4), what it carries is taken —
 *    a DL TB in it wants our feedback in the next uplink. None: CW
 *    doubles, the same TB again (the FT answers a repeat without taking
 *    it twice), given up after harq.max_retx.
 */

#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

bool mac_pt_ra_ul(const struct onrp_mac *mac)
{
	return mac->pt->as.state == ONRP_MAC_ASSOC_DONE && !mac->pt->as.alloc.valid;
}

uint8_t mac_pt_ra_len(const struct onrp_mac *mac)
{
	const struct onrp_mac_rach *r = &mac->pt->ra.rach;
	uint8_t door = (uint8_t)(r->res.len_slots ? 2U * r->res.length : r->res.length);
	uint8_t max = (uint8_t)(r->max_len_slots ? 2U * r->max_rach_length : r->max_rach_length);
	uint8_t n = mac->pt->lk.length;

	if (!mac->pt->ra.rach_ok || door < 2U) {
		return ONRP_MAC_PART_MIN; /* no RACH IE yet: the smallest part */
	}
	n = ONRP_MIN(n, (uint8_t)(door / 2U));
	if (max != 0) {
		n = ONRP_MIN(n, max);
	}
	return ONRP_MAX(n, 1U);
}

void mac_pt_ra_data_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;
	struct onrp_mac_pt_data *d = &mac->pt->d;
	uint32_t f = mac_pt_frame_of(mac, now);
	uint8_t n = mac_pt_ra_len(mac);

	if (mac_pt_ra_data_wake(mac) == 0 || (d->ra_hold != 0 && !mac_due(mac, d->ra_hold, now))) {
		return;
	}

	int len = mac_pt_ul_tb_ra(mac, f, n);

	if (len < 0 || (size_t)len > sizeof(ra->pdu)) {
		d->ra_hold = now + ONRP_PHY_FRAME_TICKS; /* not at once again */
		return;
	}
	memcpy(ra->pdu, d->tb_buf, (size_t)len);
	ra->len = (uint16_t)len;
	ra->mcs = d->tb_mcs;
	ra->subslots = (uint8_t)onrp_phy_subslots_for(ra->mcs, ra->len);
	d->ra_tb = true;
	mac_pt_ra_begin(mac, MAC_RA_DATA, now);
}

uint64_t mac_pt_ra_data_wake(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_data *d = &mac->pt->d;
	uint64_t now = mac_now(mac);

	if (mac->state != ONRP_MAC_STATE_SYNCED || mac->pt->as.state != ONRP_MAC_ASSOC_DONE ||
	    !mac_pt_ra_ul(mac) || mac->pt->ra.job != MAC_RA_NONE ||
	    !mac_pt_ul_wanted(mac, mac_pt_frame_of(mac, now))) {
		return 0;
	}
	return ONRP_MAX(now, d->ra_hold);
}

void mac_pt_ra_data_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;
	uint64_t now = mac_now(mac);
	bool sdu = false;
	int got;

	if (rx->plcf.type != ONRP_PHY_PLCF_TYPE_2 || rx->plcf.transmitter_id != mac->pt->ft.short_id ||
	    rx->plcf.receiver_id != onrp_phy_short_id(mac->env->phy)) {
		return; /* a beacon, or not to us */
	}
	got = mac_pt_dl_open(mac, rx, now, &sdu);
	if (got == 0) {
		return; /* not an answer we can open: the window runs on */
	}
	mac_pt_ra_answered(mac);
	mac->stats.data.resp++;
	if (mac->pt->as.state != ONRP_MAC_ASSOC_DONE) {
		return; /* it released us */
	}
	d->ra_tb = false;
	d->missed = 0;
	mac_pt_ul_acked(mac, mac_pt_frame_of(mac, rx->stf_time));
	if (sdu || got == MAC_DL_DUP) {
		/* A DL TB in the answer: our feedback in the next uplink. */
		d->fb_pending = true;
		d->fb_process = MAC_DL_PROCESS;
		d->fb_ack = true;
	}
}

void mac_pt_ra_data_noresp(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	mac->stats.data.miss++;
	mac_pt_ul_nacked(mac, false);
	if (!d->tb) {
		d->ra_tb = false; /* given up */
	}
	mac_pt_ra_data_tick(mac, now); /* the same TB again, or the next */
}
