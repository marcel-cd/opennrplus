// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: data to a child (TS 103 636-4 5.4.3, 5.5; doc/stack/
 * mac.md "Data on the allocation").
 *
 *  - Queue: SDUs of all children in one table (ONRP_MAC_DL_QUEUE), FIFO
 *    per child by handle. The head becomes the child's TB: one DL HARQ
 *    process per child (impl.), NDI toggled per TB, RV 0, 2, 3, 1
 *    (5.5.1), at most harq.max_retx retransmissions.
 *  - Where it goes: in the answer to the child's next uplink (ft_resp.c)
 *    or, if the child sends none, in its next listen occurrence (every
 *    listen_every-th of its link, impl., 4.7): a TX in the block's DL
 *    part, PLCF type 2 format 000 — the FT does not receive the UL part
 *    of that occurrence (the radio cannot turn from the UL window to a
 *    TX two subslots later: its gap is 26 956 of 28 800 ticks).
 *  - Feedback: in the child's next uplink (5.5.1 "or in the next packet
 *    sent after that"); none there counts as NACK. A TB sealed in an
 *    older link security state is sealed again as a new TB (new NDI):
 *    the child would refuse its HPC.
 *  - The broadcast window's IE (7.1b, ft_win_tell.c) — the transfer
 *    slot's too (7.1c) — goes in a TB of its
 *    own (an entry without an SDU, ctl): sealed for the frame it goes in
 *    (its SFN), so again before each try; never retransmitted — a NACK
 *    ends it, the next one is sealed anew. It indicates nothing.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

static struct onrp_mac_sdu_q *head(struct onrp_mac *mac, uint32_t peer)
{
	struct onrp_mac_sdu_q *best = NULL;

	for (unsigned int i = 0; i < ONRP_MAC_DL_QUEUE; i++) {
		struct onrp_mac_sdu_q *e = &mac->ft.dlq[i];

		if (e->used && e->peer == peer &&
		    (best == NULL || (int32_t)(e->handle - best->handle) < 0)) {
			best = e;
		}
	}
	return best;
}

uint8_t mac_ft_dl_queued(const struct onrp_mac *mac, uint32_t peer)
{
	uint8_t n = 0;

	for (unsigned int i = 0; i < ONRP_MAC_DL_QUEUE; i++) {
		n += mac->ft.dlq[i].used && mac->ft.dlq[i].peer == peer && !mac->ft.dlq[i].ctl;
	}
	return n;
}

void mac_ft_dl_next(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	struct onrp_mac_sdu_q *e = head(mac, c->long_id);

	/* The window's (7.1b) or transfer slot's (7.1c) IE no longer to tell: it goes. */
	while (e != NULL && e->ctl && !mac_ft_win_pending(c)) {
		e->used = false;
		e = head(mac, c->long_id);
	}

	c->d.dl_tx = 0;
	c->d.dl_free = 0;
	c->d.dl_skip = false;
	c->d.dl_ra = false;
	if (e == NULL) {
		c->d.dl_ix = MAC_NO_IX;
		c->d.dl_state = MAC_DL_NONE;
		return;
	}
	c->d.dl_ix = (uint8_t)(e - mac->ft.dlq);
	c->d.dl_state = MAC_DL_READY;
	c->d.dl_ndi ^= 1U; /* a new TB on the process (5.5.1) */
	e->built = false;
	mac_ft_resp_prepare(mac, c);
	if (c->lk.always_listen) {
		c->d.dl_try = mac_now(mac); /* at once, by the FT's timer (ft_ra.c) */
	}
}

int mac_ft_dl_build(struct onrp_mac *mac, struct onrp_mac_child *c, struct onrp_mac_sdu_q *e)
{
	if (c->d.held) {
		return -EAGAIN; /* its memory is full: not now (ft_hold.c, H1) */
	}
	if (e->built && e->epoch == c->d.epoch && (!e->ctl || e->win_ref == c->d.move_ref)) {
		return e->tb_len;
	}
	if (e->built && !e->ctl) { /* ctl: never sent before it is sealed again */
		/* The bits change: no HARQ retransmission, a new TB. */
		c->d.dl_ndi ^= 1U;
		c->d.dl_tx = 0;
	}

	struct onrp_mac_child_data *d = &c->d;
	struct onrp_mac_ie_val win;
	uint8_t kind = 0;
	bool xk = false;
	bool ie = e->ctl && mac_ft_win_ie(mac, c, d->move_ref, &win, &kind, &xk);
	uint8_t hdr = !mac_link_sec(mac, c) || d->link ? MAC_DH_DATA : MAC_DH_ONE_TIME;
	/* 4.6: a new block takes the link's MCS now — or the lowest that
	 * still carries an SDU sized for more (la.c). */
	uint8_t ceil = (uint8_t)ONRP_MAX(c->mcs_max, mac_sig_mcs(mac));
	uint8_t mcs = mac_la_fit(mac,
				 mac_la_pick(&d->la, mac_la_floor(mac, true, c->alloc.part, ceil),
					     ceil),
				 hdr, d->t2_valid, c->alloc.part, e->len);

	/* The window's IE takes the room of an SDU of 9 octets (7.1b). */
	if (hdr == MAC_DH_ONE_TIME &&
	    mac_dpdu_room(mac, mcs, hdr, d->t2_valid, c->alloc.part) < (int)e->len + (ie ? 9 : 0)) {
		/* Sized for the link HPC's shorter header, and this link has
		 * none (yet, or the child associated again): the child sets it
		 * up when asked (5.9.1.3), the SDU goes then (impl.). */
		d->hpc_req = true;
		return -EAGAIN;
	}

	const struct mac_dpdu_tx in = {
		.hdr = hdr,
		.mcs = mcs,
		.plain = !mac_link_sec(mac, c),
		.peer = c->long_id,
		.t2 = d->t2_valid,
		.t2_sn = d->t2_sn,
		.t2_rv = d->t2_rv,
		.t2_ticks = d->t2_corr,
		.sdu = e->sdu,
		.sdu_len = e->len,
		.subslots = c->alloc.part,
		.key_pref = d->key_pref,
		.alloc = ie ? &win : NULL, /* the broadcast window's (7.1b) */
	};
	uint16_t sn;
	uint32_t hpc;
	int len = mac_dpdu_build(mac, &c->tx, &in, e->tb, sizeof(e->tb), &sn, &hpc);

	if (len > 0) {
		e->built = true;
		e->epoch = d->epoch;
		e->tb_len = (uint16_t)len;
		e->tb_mcs = mcs;
		e->win = kind;
		e->xk = xk;
		e->win_gen = xk ? c->xgen : mac->ft.win.gen;
		e->win_ref = d->move_ref;
	}
	return len;
}

void mac_ft_dl_sent(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	if (c->d.dl_tx == 0) {
		mac->stats.data.tbs++;
	} else {
		mac->stats.data.retx++;
	}
	c->d.dl_tx++;
	c->d.dl_state = MAC_DL_SENT;
}

void mac_ft_dl_unsent(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	if (c->d.dl_tx > 0) {
		c->d.dl_tx--;
		if (c->d.dl_tx == 0) {
			mac->stats.data.tbs--;
		} else {
			mac->stats.data.retx--;
		}
	}
	c->d.dl_state = MAC_DL_READY;
}

/* The TB is done: delivered or given up; the next one. */
static void finish(struct onrp_mac *mac, struct onrp_mac_child *c, bool delivered)
{
	struct onrp_mac_sdu_q *e = &mac->ft.dlq[c->d.dl_ix];

	e->used = false;
	if (e->win != 0) {
		mac_ft_win_done(mac, c, e, delivered); /* told, or the next try (7.1b) */
	}
	if (!e->ctl) {
		mac_data_ind_tx(mac, c->long_id, e->handle,
				delivered ? MAC_DATA_DELIVERED : MAC_DATA_GIVEN_UP, c->d.dl_tx);
	}
	mac_ft_dl_next(mac, c);
}

void mac_ft_dl_feedback(struct onrp_mac *mac, struct onrp_mac_child *c, bool has, bool ack)
{
	if (c->d.dl_state != MAC_DL_SENT || c->d.dl_ix == MAC_NO_IX) {
		return;
	}
	if (has && ack) {
		mac->stats.data.acked++;
		/* 4.6: at its first transmission, or after more. An uplink
		 * without feedback for it meanwhile is no failure of the block,
		 * nor one the FT itself kept from it (7.1c). */
		mac_la_result(&c->d.la, c->d.dl_tx <= 1U + c->d.dl_free);
		finish(mac, c, true);
		return;
	}
	if (mac->ft.dlq[c->d.dl_ix].ctl) {
		mac->stats.data.nacked++;
		c->d.dl_skip = false;
		finish(mac, c, false); /* the window's IE: sealed anew for the next try */
		return;
	}
	if (!has && c->d.dl_skip && c->d.dl_free < mac->cfg.harq.max_retx + 1U) {
		/* The transfer slot's occurrence the FT skipped may have held the
		 * feedback (7.1c): the TB again, not counted as a failure — as
		 * many times as a TB may go again at all, then they count (a TB
		 * never given up holds every later one to the child, and the
		 * data service's buffers with them). */
		c->d.dl_skip = false;
		c->d.dl_free++;
		c->d.dl_state = MAC_DL_READY;
		return;
	}
	c->d.dl_skip = false;
	mac->stats.data.nacked++;
	if (c->d.dl_tx > mac->cfg.harq.max_retx + c->d.dl_free) {
		mac->stats.data.failed++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "DL to 0x%08x: lost after %u transmissions",
			(unsigned int)c->long_id, c->d.dl_tx);
		mac_la_result(&c->d.la, false); /* 4.6: given up */
		finish(mac, c, false);
		return;
	}
	c->d.dl_state = MAC_DL_READY; /* again, with the next RV */
	if (c->lk.always_listen) {
		c->d.dl_try = mac_now(mac);
	}
}

bool mac_ft_dl_occasion(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f)
{
	struct onrp_mac_child_data *d = &c->d;
	struct onrp_mac_sdu_q *e = &mac->ft.dlq[d->dl_ix];
	int len, ix = mac_ft_child_ix(mac, c);

	d->move_ref = f; /* the frame it goes in (a window's IE, 7.1b) */
	len = mac_ft_dl_build(mac, c, e);
	if (len < 0) {
		return false;
	}

	const struct onrp_phy_tx tx = {
		.start_time = mac_ft_frame_time(mac, f) + mac_alloc_dl(&mac->ft.fm, &c->alloc) * S,
		.handle = MAC_HANDLE(mac, MAC_H_FT_DLO, ((++d->dlo_seq & 0x7FFFFU) << 5) | (uint32_t)ix),
		.carrier = mac_ft_carrier(mac, f),
		.receiver_id = c->short_id,
		.mcs = e->tb_mcs,
		.tx_power = mac->par.tx_power_code,
		.hdr = ONRP_PHY_HDR_T2_HARQ, /* the child answers in its next UL */
		.harq = {.process = MAC_DL_PROCESS, .ndi = d->dl_ndi, .rv = mac_rv(d->dl_tx)},
		.data = e->tb,
		.len = (uint16_t)len,
	};

	if (onrp_phy_tx(mac->env->phy, &tx) != 0) {
		return false;
	}
	d->dlo_open = true;
	mac_ft_dl_sent(mac, c);
	mac_ft_resp_prepare(mac, c); /* the answer must not carry it again */
	return true;
}

void mac_ft_dl_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	uint32_t seq = MAC_H_SEQ(evt->handle);
	struct onrp_mac_child *c = &mac->ft.child[seq & 0x1FU];

	if (evt->type != ONRP_PHY_EVT_OP_DONE || !c->used || !c->d.dlo_open ||
	    (seq >> 5) != (c->d.dlo_seq & 0x7FFFFU)) {
		return;
	}
	c->d.dlo_open = false;
	if (evt->result != ONRP_PHY_OK) {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "DL occurrence to 0x%08x: %s", (unsigned int)c->long_id,
			onrp_phy_result_str(evt->result));
		if (c->d.dl_state == MAC_DL_SENT) {
			mac_ft_dl_unsent(mac, c);
			mac_ft_resp_prepare(mac, c);
		}
	}
}

void mac_ft_dl_flush(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	for (unsigned int i = 0; i < ONRP_MAC_DL_QUEUE; i++) {
		struct onrp_mac_sdu_q *e = &mac->ft.dlq[i];

		if (e->used && e->peer == c->long_id) {
			e->used = false;
			if (!e->ctl) {
				mac_data_ind_tx(mac, c->long_id, e->handle, MAC_DATA_FLUSHED,
						i == c->d.dl_ix ? c->d.dl_tx : 0U);
			}
		}
	}
	c->d.dl_ix = MAC_NO_IX;
	c->d.dl_state = MAC_DL_NONE;
}
