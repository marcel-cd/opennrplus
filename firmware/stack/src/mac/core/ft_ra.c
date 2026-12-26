// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: data off the allocation (doc/architecture.org
 * "Airtime rules"; TS 103 636-4 5.3).
 *
 *  - From the door: a data PDU of a child (its link has no allocation:
 *    it sends up by random access) — PLCF type 2 format 001, the door RX being continuous.
 *    Opened on the link's counter like an uplink on the allocation
 *    (ft_data.c), no T2 (the child follows the Cluster Beacons); a PDU
 *    seen already (its HPC, SN: a retransmission after our answer got
 *    lost) is answered again, not delivered again. Association
 *    signalling goes to ft_assoc.c.
 *  - The answer in its response window (5.3.4: from n + D + 1, one
 *    frame), at the first free block, filling the child's part: its DL
 *    TB if one is ready, else a control PDU with a One time HPC of its
 *    own (S1): the child opens it whatever it knows of the link HPC —
 *    the answer to its Resynchronizing HPC is what tells it (impl.; on
 *    the allocation that answer is sealed before, ft_resp.c). No DL TB
 *    in that answer. A PDU from us in the window is the child's
 *    acknowledgement (5.3.4: no collision).
 *  - A child that announced its own random access window (Random Access
 *    Resource IE in its Association Request, 6.4.3.4: every subslot, it
 *    always listens) gets its DL TB at once, in the first free block of
 *    our frame (impl.: our own resource, no LBT).
 *  - Feedback for such a TB comes in the child's next uplink (5.5.1);
 *    none there is a NACK. A child that listens sends one by random
 *    access at once: without it by 3 door periods (impl.), the TB goes
 *    again; harq.max_retx as on the allocation.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"


/* Association signalling (a request or a release), not data. */
static bool is_assoc(const struct onrp_mac *mac, const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_hdr h;
	struct mac_updu u;

	if (onrp_mac_hdr_decode(rx->data, rx->len, &h) < 0) {
		return true; /* its errors are counted there */
	}
	if (h.type != ONRP_MAC_HDR_UNICAST) {
		return h.type != ONRP_MAC_HDR_DATA;
	}
	return mac_updu_open(mac, rx->data, rx->len, &u) != 0 || u.has_req || u.has_rel;
}

/* The answer: its DL TB, else a control PDU, filling its part. */
static void respond(struct onrp_mac *mac, struct onrp_mac_child *c,
		    const struct onrp_phy_rx_info *rx, bool fresh)
{
	struct onrp_mac_child_data *d = &c->d;
	uint8_t hd = onrp_phy_harq_delay(mac->env->phy);
	/* The grid from the frame it came in (a router's drifts). */
	uint64_t grid = mac_ft_frame_time(mac, mac_ft_frame_of(mac, rx->stf_time));
	uint64_t open = onrp_phy_harq_resp_time(rx->stf_time, rx->plcf.subslots, grid, hd);
	uint64_t from = ONRP_MAX(open, mac_earliest(mac, mac_now(mac), ONRP_PHY_OP_TX));
	bool dl = d->dl_state == MAC_DL_READY && d->dl_ix != MAC_NO_IX && !d->dl_utx && !fresh;
	uint8_t pdu[ONRP_MAC_TB_MAX];
	const uint8_t *buf = pdu;
	uint32_t f;
	uint8_t blk;
	uint8_t mcs = mac_sig_mcs(mac);
	int len;

	if (!mac_ft_utx_slot(mac, from, open + ONRP_PHY_FRAME_TICKS, c->alloc.part, &f, &blk)) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "data from 0x%08x: no slot to answer in",
			(unsigned int)c->long_id);
		return;
	}
	if (dl) {
		struct onrp_mac_sdu_q *e = &mac->ft->dlq[d->dl_ix];

		d->move_ref = f; /* the frame it goes in (a window's IE) */
		len = mac_ft_dl_build(mac, c, e);
		buf = e->tb;
		mcs = e->tb_mcs;
		dl = len > 0; /* else it waits for the link HPC (ft_dl.c) */
	}
	if (!dl) {
		uint8_t hk = mac_ft_hdr_kind(mac, c);
		struct onrp_mac_route_ie ch;
		struct onrp_mac_ie_val cb, rach;
		/* F1: the cell's next channel, as in an answer on a slot. */
		bool mv = mac->ft->mv_on && f < mac->ft->mv_frame;

		if (mv) {
			mac_ft_cb_ie(mac, f,
				     (uint32_t)mac_fmap_ul(&mac->ft->fm, blk) * 10000U /
					     ONRP_PHY_SUBSLOTS_PER_FRAME,
				     &cb);
			mac_ft_rach_ie(mac, f, &rach);
		}

		/* E1: a child without a slot (random access only, always
		 * listening — one that may route) hears its parent's word here. */
		mac_ft_route_channels(mac, &ch);
		ch.need = c->route_for != 0U;

		const struct mac_dpdu_tx in = {
			.hdr = hk == MAC_DH_DATA && mac_link_sec(mac, c) ? MAC_DH_ONE_TIME : hk,
			.mcs = mac_ft_link_mcs(mac, c),
			.plain = !mac_link_sec(mac, c),
			.peer = c->long_id,
			.subslots = c->alloc.part,
			.key_pref = d->key_pref,
			.mem_full = mac->ft->mem_full, /* H1 */
			.route = mac_ft_route_ie(c),
			.route_ch = &ch,
			.cb = mv ? &cb : NULL,
			.cb_rach = mv ? &rach : NULL,
		};
		uint16_t sn;
		uint32_t hpc;

		len = mac_dpdu_build(mac, &c->tx, &in, pdu, sizeof(pdu), &sn, &hpc);
		buf = pdu;
		mcs = in.mcs;
	}
	if (len < 0 || mac_ft_utx_send(mac, MAC_UTX_DATA, c->long_id, c->short_id, buf,
				       (uint16_t)len, mcs, f, blk,
				       mac_fmap_ul(&mac->ft->fm, blk)) != 0) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "answer to 0x%08x: not sent (%d)",
			(unsigned int)c->long_id, len);
		return;
	}
	if (dl) {
		d->dl_ra = true;
		d->dl_utx = true;
		d->dl_utx_seq = mac->ft->utx_seq;
		d->dl_at = mac_ft_frame_time(mac, f);
		mac_ft_dl_sent(mac, c);
	}
}

/* A data PDU of child c from the door. */
static void ra_data(struct onrp_mac *mac, struct onrp_mac_child *c,
		    const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_child_data *d = &c->d;
	const struct onrp_phy_fb *fb = &rx->plcf.fb;
	bool has = (fb->format == ONRP_PHY_FB_FORMAT_1 || fb->format == ONRP_PHY_FB_FORMAT_6) &&
		   ONRP_PHY_FB1_PROCESS(fb->info) == MAC_DL_PROCESS;
	struct mac_dpdu_rx dp;
	int err;

	if (has) {
		mac_la_fb(&d->la, ONRP_PHY_FB1_CQI(fb->info)); /* link adaptation */
	}
	/* Its feedback for our DL TB, wherever that went (none: NACK). */
	mac_ft_dl_feedback(mac, c, has, has && fb->format == ONRP_PHY_FB_FORMAT_1 &&
					   ONRP_PHY_FB1_ACK(fb->info));
	err = mac_dpdu_open(mac, &d->rx, &c->tx, c->long_id, !mac_link_sec(mac, c), rx->data,
			    rx->len, &dp);
	if (err == -EALREADY) {
		mac->stats.data.dup++; /* our answer got lost: answer again */
		respond(mac, c, rx, true);
		return;
	}
	if (err == -EBADMSG || err == -ENOENT || err == -EACCES) {
		mac->stats.sec_err++;
		d->hpc_req = mac_link_sec(mac, c); /* 5.9.1.3: ask for a resync */
		return;
	}
	if (err) {
		mac->stats.rx_bad++;
		return;
	}
	bool fresh = dp.secured && dp.has_iv && dp.iv_type == ONRP_MAC_IV_RESYNC_HPC;

	if (fresh) {
		mac_ft_link_setup(mac, c, dp.hpc, dp.hdr.sn);
	} else if (dp.secured) {
		onrp_sec_rx_accept(&d->rx, dp.hpc, dp.hdr.sn);
	}
	if (dp.secured) {
		d->key_pref = (uint8_t)(dp.key_index + 1U); /* its pair (K2) */
	}
	mac->stats.rx++;
	mac->stats.data.ra_rx++;
	c->last_seen = rx->stf_time;
	c->rssi_2 = rx->rssi_2;
	c->snr = rx->snr;
	mac_la_heard(&d->la, rx->snr); /* link adaptation */
	mac_st(&d->cqi_pub, mac_la_cqi(&d->la));
	mac->stats.data.keepalive += dp.keepalive;
	mac_ft_child_held(mac, c, dp.mem_full); /* H1, from a router below */
	if (dp.has_ask) {
		mac_ft_route_ask(mac, c, &dp.ask, rx->stf_time);
	}
	if (dp.sdu != NULL) {
		mac->stats.data.rx++;
		mac_data_ind_rx(mac, c->long_id, c->short_id, onrp_mac_link_pledge(mac, c->long_id),
				rx, &dp);
	}
	if (dp.has_rel) {
		mac_ft_released(mac, c, dp.rel_cause);
		return;
	}
	respond(mac, c, rx, fresh);
}

void mac_ft_door_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_child *c = mac_ft_child_by_short(mac, rx->plcf.transmitter_id);

	if (c == NULL || rx->truncated || rx->plcf.type != ONRP_PHY_PLCF_TYPE_2 ||
	    c->release_pending || is_assoc(mac, rx)) {
		mac_ft_assoc_on_rx(mac, rx);
		return;
	}
	ra_data(mac, c, rx);
	mac_ft_arm(mac); /* feedback may have made a TB ready */
}

void mac_ft_ra_dl(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	struct onrp_mac_child_data *d = &c->d;
	uint64_t now = mac_now(mac);
	uint64_t from = mac_earliest(mac, now, ONRP_PHY_OP_TX);
	uint32_t f;
	uint8_t blk;

	/* A child that knows a transfer slot (told, or its end to be told)
	 * sends there in every frame, and its TB goes in the answer
	 * (ft_resp.c): sent at once it met that slot's own windows, failed
	 * and was tried again without end — the child was never told the
	 * slot's end, and nothing after it (the bench, 2026-12-14). */
	if (!c->used || !c->lk.always_listen || c->release_pending || d->dl_state != MAC_DL_READY ||
	    d->dl_ix == MAC_NO_IX || mac_ft_xfer_knows(c)) {
		d->dl_try = 0;
		return;
	}
	if (d->dl_utx) {
		/* The TB before it is still with the radio: a frame on. Its try
		 * cleared here, the TB waited for ever (the bench, 2026-12-14:
		 * a child was never told its transfer slot's end, and nothing
		 * after it — the update's "take into use" — reached it). */
		d->dl_try = now + ONRP_PHY_FRAME_TICKS;
		return;
	}
	if (!mac_ft_utx_slot(mac, from, from + 2U * ONRP_PHY_FRAME_TICKS, c->alloc.part, &f, &blk)) {
		d->dl_try = now + ONRP_PHY_FRAME_TICKS; /* again a frame on */
		d->dl_noblock++;
		return;
	}
	d->dl_try = 0;
	d->move_ref = f; /* the frame it goes in (a window's IE) */

	struct onrp_mac_sdu_q *e = &mac->ft->dlq[d->dl_ix];
	int len = mac_ft_dl_build(mac, c, e);
	int err = len < 0 ? len
			  : mac_ft_utx_send(mac, MAC_UTX_DATA, c->long_id, c->short_id, e->tb,
					    (uint16_t)len, e->tb_mcs, f, blk,
					    mac_fmap_ul(&mac->ft->fm, blk));

	if (err != 0) {
		d->dl_fails++;
		d->dl_err = (int16_t)err;
		/* Not now (its memory full, its link's HPC asked for, both
		 * unicast TX slots taken): again a frame on. Left at 0 it waited
		 * for an event that may never come, and every later message to
		 * the child behind it (the bench: the update's control
		 * never reached a router for 20 minutes). */
		d->dl_try = now + ONRP_PHY_FRAME_TICKS;
		return;
	}
	d->dl_ra = true;
	d->dl_utx = true;
	d->dl_utx_seq = mac->ft->utx_seq;
	d->dl_at = mac_ft_frame_time(mac, f);
	mac_ft_dl_sent(mac, c);
}

/* A child that always listens has a TB ready and no try planned for it:
 * every way a TB becomes ready (again) is meant to plan one, and one that
 * did not left the child without any message from then on. */
static bool ready_unplanned(const struct onrp_mac_child *c)
{
	const struct onrp_mac_child_data *d = &c->d;

	return d->dl_state == MAC_DL_READY && d->dl_ix != MAC_NO_IX && d->dl_try == 0 &&
	       !d->dl_utx && !c->release_pending && !mac_ft_xfer_knows(c);
}

uint64_t mac_ft_ra_wake(const struct onrp_mac *mac)
{
	uint64_t wait = (uint64_t)MAC_ACK_DOORS * mac->cfg.rach.every_frames * ONRP_PHY_FRAME_TICKS;
	uint64_t at = 0;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];
		const struct onrp_mac_child_data *d = &c->d;
		uint64_t t = d->dl_try;

		if (!c->used || !c->lk.always_listen) {
			continue;
		}
		if (ready_unplanned(c)) {
			t = mac_now(mac); /* whatever made it ready again: now */
		}
		if (d->dl_state == MAC_DL_SENT && d->dl_ra && !d->dl_utx) {
			t = d->dl_at + wait + 1U;
		}
		if (t != 0 && (at == 0 || t < at)) {
			at = t;
		}
	}
	return at;
}

void mac_ft_ra_tick(struct onrp_mac *mac, uint64_t now)
{
	uint64_t wait = (uint64_t)MAC_ACK_DOORS * mac->cfg.rach.every_frames * ONRP_PHY_FRAME_TICKS;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft->child[i];
		struct onrp_mac_child_data *d = &c->d;

		if (!c->used || !c->lk.always_listen) {
			continue;
		}
		if (d->dl_state == MAC_DL_SENT && d->dl_ra && !d->dl_utx && now > d->dl_at + wait) {
			mac_ft_dl_feedback(mac, c, false, false); /* no feedback: again */
		}
		if (ready_unplanned(c)) {
			d->dl_try = now;
		}
		if (d->dl_try != 0 && mac_due(mac, d->dl_try, now)) {
			mac_ft_ra_dl(mac, c);
		}
	}
}

void mac_ft_ra_utx_done(struct onrp_mac *mac, uint32_t peer, uint32_t seq, uint8_t result)
{
	struct onrp_mac_child *c = mac_ft_child_find(mac, peer);

	if (c == NULL || !c->d.dl_utx || c->d.dl_utx_seq != seq) {
		return;
	}
	c->d.dl_utx = false;
	if (result != ONRP_PHY_OK && c->d.dl_state == MAC_DL_SENT) {
		mac_ft_dl_unsent(mac, c); /* not on air: again, a frame on (at
					   * once it failed again in the same
					   * moment, without end) */
		c->d.dl_try = c->lk.always_listen ? mac_now(mac) + ONRP_PHY_FRAME_TICKS : 0;
	}
	mac_ft_arm(mac);
}
