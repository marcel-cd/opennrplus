// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: its occurrences once associated (TS 103 636-4 5.4.3;
 * doc/stack/mac.org "Data on the allocation").
 *
 *  - Each occurrence of the allocation: if it has something to send
 *    (an SDU, a retransmission, feedback for a DL TB, its Resynchronizing
 *    HPC, the keep-alive) a UL in its UL part — PLCF type 2 format 000,
 *    process 0 (pt_harq.c) — and the window for the answer at n + D + 1
 *    (D: the FT's HARQ feedback delay), opened t2.guard_us early as far
 *    as the radio's gap after the UL allows. Else it skips the occurrence
 *    (5.4.3 "should skip"), unless it is a listen occurrence (every
 *    listen_every-th the FT gave, impl.): then only the DL window
 *    (t2.guard_us on both sides), where the FT can reach it.
 *  - Skipped: occurrences that touch a planned Cluster Beacon window
 *    (impl.; only while it follows beacons) or the old slot of a child
 *    that moves in its router's cell (rule T3 c), or the time of a try of
 *    another parent (pt_try.c); all before the grid has a rate (two
 *    Cluster Beacons, T2; impl.).
 *  - The first UL after the association carries the Resynchronizing HPC (S1).
 *  - Its transfer slot (pt_xfer.c): the earlier of the two is the
 *    next occurrence; in the slot's frames it always sends and listens.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

static void plan(struct onrp_mac *mac, uint64_t now);

/* Associated, or releasing on the allocation. */
static bool active(const struct onrp_mac *mac)
{
	return mac->pt->as.state == ONRP_MAC_ASSOC_DONE ||
	       (mac->pt->as.state == ONRP_MAC_ASSOC_RELEASING && mac->pt->d.release);
}

void mac_pt_data_begin(struct onrp_mac *mac, uint64_t now, uint32_t ft_hpc, uint16_t ft_sn,
		       uint16_t ul_period_s)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	*d = (struct onrp_mac_pt_data){.tb_q = MAC_NO_IX, .ul_period_s = ul_period_s,
				       .anchor_t2 = d->anchor_t2, .ul_seq = d->ul_seq,
				       .dl_seq = d->dl_seq};
	onrp_sec_rx_init(&d->rx);
	/* Its broadcast window's counter goes on from window to window
	 * (ft_win.c): an old window's PDU is no new one. */
	onrp_sec_rx_init(&mac->pt->win.rx);
	if (mac_sec_on(mac)) {
		/* The response's (HPC, SN): the FT's later PDUs are newer. */
		onrp_sec_rx_sync(&d->rx, ft_hpc, ft_sn);
		d->resync = true;
	}
	d->ka_frame = mac_pt_frame_of(mac, now) + mac_ul_period_frames(mac);
	/* CB_M = 1 (6.4.3.18): the grid by T2 once the first correction
	 * came (pt_t2.c); the beacons until then. */
	d->t2_at = now;
	plan(mac, now);
}

void mac_pt_data_end(struct onrp_mac *mac)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	if (d->occ_ul) {
		(void)onrp_phy_cancel(mac->env->phy, MAC_HANDLE(mac, MAC_H_PT_UL, d->ul_seq));
	}
	if (d->occ_rx) {
		(void)onrp_phy_cancel(mac->env->phy, MAC_HANDLE(mac, MAC_H_PT_DL, d->dl_seq));
	}
	d->ul_seq++; /* their OP_DONEs are ignored */
	d->dl_seq++;
	d->occ_ul = d->occ_rx = false;
	d->occ_wake = 0;
	/* 5.8.6: buffers go with the association. */
	for (unsigned int i = 0; i < ONRP_MAC_UL_QUEUE; i++) {
		if (d->q[i].used) {
			d->q[i].used = false;
			mac_data_ind_tx(mac, d->q[i].peer, d->q[i].handle, MAC_DATA_FLUSHED,
					i == d->tb_q ? d->rv_ix : 0U);
		}
	}
	d->tb = false;
	d->tb_q = MAC_NO_IX;
	d->tb_rel = d->release = false;
	d->t2_only = false;
	onrp_sec_tx_leap(&mac->pt->as.tx, &d->rx); /* the next one: nothing of this one (S1) */
	if (onrp_sec_tx_spent(&mac->pt->as.tx)) {
		mac->pt->as.tx_ready = false; /* at its end: the next one draws a new counter */
	}
	mac_pt_win_drop(mac, "the association ended");
	mac_pt_xfer_drop(mac, "the association ended");
	mac_pt_cb_resume(mac, mac_now(mac)); /* still synced: beacons again */
}

void mac_pt_data_realloc(struct onrp_mac *mac, uint64_t now)
{
	if (!mac->pt->d.occ_ul && !mac->pt->d.occ_rx) {
		plan(mac, now); /* else the old slot's DL window end plans it */
	}
}

uint64_t mac_pt_data_wake(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_data *d = &mac->pt->d;

	return active(mac) && !d->occ_ul && !d->occ_rx ? d->occ_wake : 0;
}

/* The next occurrence the radio can still make, clear of a planned
 * Cluster Beacon window. */
static void plan(struct onrp_mac *mac, uint64_t now)
{
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;
	struct onrp_mac_pt_data *d = &mac->pt->d;
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_TX) + mac->env->margin;
	uint32_t g = mac_t2_guard(mac);
	uint32_t f = mac_alloc_next(&as->alloc, mac_pt_frame_of(mac, earliest) + 1U);
	uint64_t clo, chi;
	bool cb = mac_pt_cb_window(mac, &clo, &chi);

	d->occ_wake = 0;
	if (!as->alloc.valid) {
		return; /* random access only */
	}
	/* Not before the grid has a rate (two Cluster Beacons, or T2): at
	 * 40 ppm a 1-s-old single-beacon anchor is 40 µs off, an answer then
	 * lands a subslot later (5.5.1, n where the reception ended). */
	if (!mac->pt->drift_valid && !d->t2_valid) {
		return;
	}
	uint32_t xf;
	uint64_t xlo;
	bool x = mac_pt_xfer_next(mac, earliest, &xf, &xlo);
	/* Its cell, when it runs: a stopped one's state (its children's moves,
	 * its plans) is stale — on the bench it kept every uplink back, the
	 * parent forgot the node, the node never noticed. */
	const struct onrp_mac *cell =
		MAC_CELL(mac) != NULL && MAC_CELL(mac)->running ? MAC_CELL(mac) : NULL;

	for (int i = 0; i < 64; i++, f = mac_alloc_next(&as->alloc, f + 1U)) {
		uint64_t fs = mac_pt_frame_start(mac, f);
		uint64_t lo = fs + as->ul_start * S - g;
		uint64_t hi = fs + (as->dl_start + as->len) * S + g;

		if (x && xlo < lo) {
			break; /* its transfer slot comes first */
		}
		/* A router: its cell keeps the slot free (T3) — but what the cell
		 * handed the radio before the slot moved (a door RX) goes
		 * first: the new slot's first occurrence that meets it is skipped
		 * (impl.). */
		if (lo > earliest && (!cb || hi < clo || lo > chi) && !mac_pt_try_meets(mac, lo, hi) &&
		    (cell == NULL ||
		     (!mac_ft_moving_meets(cell, lo, hi) &&
		      (f > d->moved_frame + as->alloc.repeat ||
		       mac_ft_cell_free(cell, lo, hi))))) {
			d->occ_frame = f;
			d->occ_lo = lo;
			d->occ_x = false;
			d->occ_wake = lo - mac_wake_ahead(mac, ONRP_PHY_OP_TX);
			return;
		}
	}
	if (x) {
		d->occ_frame = xf;
		d->occ_lo = xlo;
		d->occ_x = true;
		d->occ_wake = xlo - mac_wake_ahead(mac, ONRP_PHY_OP_TX);
	}
}

void mac_pt_occ_parts(const struct onrp_mac *mac, uint8_t *ul, uint8_t *dl, uint8_t *ulen,
		      uint8_t *dlen)
{
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;
	const struct onrp_mac_pt_xfer *x = &mac->pt->xfer;
	bool xo = mac->pt->d.occ_x && x->on;

	*ul = xo ? x->ul : as->ul_start;
	*dl = xo ? x->dl : as->dl_start;
	*ulen = xo ? x->len : as->len;
	*dlen = xo ? x->dlen : as->len;
}

static bool ul_send(struct onrp_mac *mac, uint64_t now, uint64_t t)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;
	struct onrp_phy_harq h;
	int len = mac_pt_ul_tb(mac, d->occ_frame, &h);

	if (len < 0 || t < mac_earliest(mac, now, ONRP_PHY_OP_TX)) {
		return false;
	}

	const struct onrp_phy_tx tx = {
		.start_time = t,
		.handle = MAC_HANDLE(mac, MAC_H_PT_UL, ++d->ul_seq),
		.carrier = mac_pt_carrier(mac, t),
		.receiver_id = mac->pt->ft.short_id,
		.mcs = d->tb_mcs,
		.tx_power = mac->par.tx_power_code,
		.hdr = ONRP_PHY_HDR_T2_HARQ,
		.harq = h,
		/* 5.5.1: feedback for the FT's DL TB "in the next packet", with
		 * the CQI of what we hear from it (link adaptation, Table 6.2.2-3). */
		.fb = d->fb_pending ? (struct onrp_phy_fb){.format = ONRP_PHY_FB_FORMAT_1,
							   .info = onrp_phy_fb1_info(
								   d->fb_process, d->fb_ack, 0,
								   mac_la_cqi(&d->la))}
				    : (struct onrp_phy_fb){0},
		.data = d->tb_buf,
		.len = (uint16_t)len,
	};

	if (onrp_phy_tx(mac->env->phy, &tx) != 0) {
		return false;
	}
	d->fb_sent = d->fb_pending;
	d->fb_pending = false;
	if (d->rv_ix == 0) {
		mac->stats.data.tbs++;
	} else {
		mac->stats.data.retx++;
	}
	mac->stats.data.keepalive += d->tb_ka && d->rv_ix == 0;
	uint8_t ul, dl, ulen, dlen;

	mac_pt_occ_parts(mac, &ul, &dl, &ulen, &dlen); /* T2 counts from its UL's subslot */
	mac_pt_t2_record(mac, d->tb_sn, h.rv, d->occ_frame, ul, t);
	return true;
}

static void run(struct onrp_mac *mac, uint64_t now)
{
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;
	struct onrp_mac_pt_data *d = &mac->pt->d;
	uint32_t f = d->occ_frame;
	uint64_t fs = mac_pt_frame_start(mac, f);
	uint8_t ul, dl, len, dlen;
	uint64_t t;
	bool listen;

	if (d->occ_x && !mac->pt->xfer.on) {
		d->occ_wake = 0;
		plan(mac, now); /* the transfer slot went meanwhile */
		return;
	}
	mac_pt_occ_parts(mac, &ul, &dl, &len, &dlen);
	t = fs + ul * S;
	/* In its transfer slot it always sends and listens. */
	listen = d->occ_x || mac_alloc_listen(&as->alloc, f);
	d->occ_wake = 0;
	d->occ_t = t;
	d->occ_heard = d->occ_fb = false;
	mac_pt_lis_before(mac, d->occ_lo); /* always listening ends first */
	mac_pt_win_before(mac, t); /* the broadcast window's RX: before its UL */
	/* Without an allocation it sends up by random access. */
	d->occ_ul = !mac_pt_ra_ul(mac) && (d->occ_x || mac_pt_ul_wanted(mac, f)) &&
		    ul_send(mac, now, t);
	if (d->occ_ul || listen) {
		/* The answer at n + D + 1 (5.5.1), or the DL part. */
		uint64_t at = d->occ_ul ? onrp_phy_harq_resp_time(t, len, fs, mac->pt->ra.ft_delay)
					: fs + dl * S;
		uint32_t early = d->occ_ul ? mac_t2_early(mac, (uint32_t)(at - t - len * S))
					   : mac_t2_guard(mac);
		const struct onrp_phy_rx rx = {
			.start_time = at - early,
			.handle = MAC_HANDLE(mac, MAC_H_PT_DL, ++d->dl_seq),
			.duration = early + dlen * ONRP_PHY_SUBSLOT_TICKS + mac_t2_guard(mac),
			.carrier = mac_pt_carrier(mac, at),
			.mode = ONRP_PHY_RX_SEMICONTINUOUS,
			.receiver_filter = onrp_phy_short_id(mac->env->phy),
		};

		d->occ_rx = onrp_phy_rx(mac->env->phy, &rx) == 0;
	}
	if (!d->occ_ul && !d->occ_rx) {
		plan(mac, now);
	}
}

void mac_pt_data_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	if (!active(mac)) {
		return;
	}
	mac_pt_t2_tick(mac, now);
	if (d->occ_ul || d->occ_rx) {
		return;
	}
	if (d->occ_wake == 0) {
		plan(mac, now);
	}
	if (mac_due(mac, d->occ_wake, now)) {
		run(mac, now);
	}
}

/* The UL of an occurrence is done. */
static void ul_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	if (evt->type != ONRP_PHY_EVT_OP_DONE || MAC_H_SEQ(evt->handle) != (d->ul_seq & 0xFFFFFFU)) {
		return;
	}
	if (evt->result != ONRP_PHY_OK) {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: UL %s", onrp_phy_result_str(evt->result));
		d->occ_ul = false; /* not on air: no answer to wait for */
	} else if (d->tb_rel) { /* 5.8.6: released once the PHY confirms the TX */
		mac->stats.releases++;
		mac_pt_assoc_drop(mac, ONRP_MAC_ASSOC_RELEASED, d->rel_cause, false);
		mac_pt_try_released(mac, evt->time); /* a move goes on */
	}
}

/* The DL window of an occurrence: what came, its end. */
static void dl_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;

	if (MAC_H_SEQ(evt->handle) != (d->dl_seq & 0xFFFFFFU)) {
		return;
	}
	if (evt->type == ONRP_PHY_EVT_RX || evt->type == ONRP_PHY_EVT_RX_ERR) {
		mac_pt_dl_rx(mac, evt);
		return;
	}
	if (evt->type != ONRP_PHY_EVT_OP_DONE) {
		return;
	}
	d->occ_rx = false;
	mac->stats.data.win_err += !mac_ran(evt->result) && evt->result != ONRP_PHY_ERR_CANCELED;
	if (d->occ_x) {
		mac_pt_xfer_ran(mac, d->occ_ul, d->occ_heard);
	}
	/* Its UL went unanswered: the FT did not hear it (it may keep a frame
	 * for itself) — the feedback it carried again in the next one
	 * (5.5.1, impl.: it names the process, so it stays true). */
	if (d->occ_ul && !d->occ_heard && d->fb_sent && !d->fb_pending) {
		d->fb_pending = true;
	}
	d->fb_sent = false;
	if (d->occ_ul && !mac_ran(evt->result) && evt->time < d->occ_t) {
		/* The radio refused the window before the UL went: no answer
		 * could be heard, so the UL does not go either; the TB waits
		 * for the next occurrence — the FT did not fail. */
		(void)onrp_phy_cancel(mac->env->phy, MAC_HANDLE(mac, MAC_H_PT_UL, d->ul_seq));
		d->ul_seq++; /* its OP_DONE is ignored */
		d->occ_ul = false;
	} else if (d->occ_ul) {
		d->occ_ul = false;
		mac_pt_ul_done(mac, evt->time); /* may end the association */
	}
	if (active(mac)) {
		plan(mac, evt->time);
	}
}

void mac_pt_data_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	if (MAC_H_KIND(evt->handle) == MAC_H_PT_UL) {
		ul_evt(mac, evt);
	} else {
		dl_evt(mac, evt);
	}
	/* Whatever changed (a release, a lost FT, the next occurrence). */
	mac_pt_timer_arm(mac);
}
