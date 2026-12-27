// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: SDUs into its broadcast window (rules R2, M1).
 *
 *  - One PDU a frame, one MAC SDU (user plane flow 1) in it, each sent
 *    once: no HARQ (a broadcast has no feedback, 5.5); a child that
 *    missed one asks for it by unicast (M1, the layer above).
 *  - The PDU (6.3.3.4): the RD Broadcasting header, MAC security as the
 *    cluster's (5.9.1.3: a Security Info IE with a One time HPC of the
 *    window's own counter, the IV's receiver the broadcast address),
 *    padded to the DL part (tb.c). PLCF type 1 (6.2.1: no Receiver
 *    Identity, to everyone), the FT's own resource, no LBT (impl.).
 *  - MCS: the lowest of the links of the children it is for now,
 *    at least what the SDU needs in the part.
 *  - Not in a frame where the block's DL part is taken by other work:
 *    a beacon, the door and its answers, a last-minute scan or a
 *    re-scan, a child's occurrence (old slot too), a unicast TX, a
 *    router's reservations and its PT's claims (T3), or subslots the
 *    last-minute scan found busy (5.1.3). Nothing goes before a child
 *    knows the window. Decided at the frame's work, after the rest
 *    (ft_work.c); later plans keep off its block (ft_child.c, ft_resv.c).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S  ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)
#define SS ONRP_PHY_SUBSLOTS_PER_FRAME

/* The oldest SDU waiting, -1 none. */
static int head(const struct onrp_mac_ft_win *w)
{
	int b = -1;

	for (int i = 0; i < (int)ONRP_MAC_WIN_QUEUE; i++) {
		if (w->q[i].used && (b < 0 || (int32_t)(w->q[i].handle - w->q[b].handle) < 0)) {
			b = i;
		}
	}
	return b;
}

static uint8_t room(const struct onrp_mac_ft_win *w)
{
	uint8_t n = 0;

	for (unsigned int i = 0; i < ONRP_MAC_WIN_QUEUE; i++) {
		n += !w->q[i].used;
	}
	return n;
}

static void indicate(struct onrp_mac *mac, uint32_t handle, bool sent)
{
	const struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_WIN_TX,
		.win_tx = {.handle = handle, .sent = sent, .room = room(&mac->ft->win)},
	};

	mac_indicate(mac, &ind);
}

int onrp_mac_win_send(struct onrp_mac *mac, const uint8_t *sdu, size_t len)
{
	struct onrp_mac_ft_win *w;

	if (mac == NULL || mac->env == NULL || !MAC_FT(mac) || sdu == NULL ||
	    len == 0) {
		return -EINVAL;
	}
	w = &mac->ft->win;
	if (!w->open || !mac->running) {
		return -EAGAIN;
	}
	if (len > onrp_mac_win_max(mac)) {
		return -EMSGSIZE;
	}
	for (unsigned int i = 0; i < ONRP_MAC_WIN_QUEUE; i++) {
		struct onrp_mac_win_sdu *q = &w->q[i];

		if (q->used) {
			continue;
		}
		w->seq = w->seq >= 0x7FFFFFFFU ? 1U : w->seq + 1U;
		q->used = true;
		q->handle = w->seq;
		q->len = (uint16_t)len;
		memcpy(q->sdu, sdu, len);
		mac_ft_arm(mac);
		return (int)q->handle;
	}
	return -ENOBUFS;
}

void mac_ft_win_flush(struct onrp_mac *mac)
{
	struct onrp_mac_ft_win *w = &mac->ft->win;

	for (unsigned int i = 0; i < ONRP_MAC_WIN_QUEUE; i++) {
		if (w->q[i].used && !(w->tx_open && w->tx_ix == i)) { /* that one goes */
			w->q[i].used = false;
			indicate(mac, w->q[i].handle, false);
		}
	}
}

static bool told(const struct onrp_mac *mac)
{
	uint8_t t, n;

	mac_ft_win_count(mac, &t, &n);
	return t != 0U;
}

uint32_t mac_ft_win_next(const struct onrp_mac *mac)
{
	const struct onrp_mac_ft_win *w = &mac->ft->win;

	if (!w->open || w->tx_open || head(w) < 0 || !told(mac)) {
		return UINT32_MAX;
	}
	/* Never a frame gone by (a queue that waited). */
	return ONRP_MAX(ONRP_MAX(w->next, w->first), mac_ft_frame_of(mac, mac_now(mac)) + 1U);
}

bool mac_ft_win_tx_in(const struct onrp_mac *mac, uint32_t f)
{
	return mac->ft->win.tx_open && mac->ft->win.tx_frame == f;
}

static uint64_t span_in(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a,
			uint32_t f)
{
	uint64_t s = mac_alloc_in(a, f) ? mac_alloc_span(fm, a) : 0U;

	/* A block 0 window of the next frame opens in this one. */
	return s | (a->block == 0 && mac_alloc_in(a, f + 1U) ? 1ULL << (SS - 1U) : 0U);
}

/* The block's DL part is taken in frame f. */
static bool taken(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_ft_state *ft = mac->ft;
	const struct onrp_mac_fmap_info *fm = &ft->fm;
	uint64_t m = mac_ft_win_mask(mac, f);
	uint64_t used = mac_ft_resv_mask(mac, f, true) | mac_ft_claim_mask(mac, f) |
			mac_ft_xfer_mask(mac, f);

	if (f == ft->next_lms || (ft->lms_busy_op && f == ft->lms_frame) ||
	    (ft->rescan && f - ft->scan_frame < ft->scan_run)) {
		return true; /* the whole frame is measured */
	}
	used |= mac_ft_beacon_in(mac, f) ? (1ULL << fm->beacon_len) - 1U : 0U;
	used |= mac_ft_door_frame(mac, f) ? mac_fmap_door_mask(fm) : 0U;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &ft->child[i];

		if (c->used) {
			used |= span_in(fm, &c->alloc, f);
			used |= c->moving ? span_in(fm, &c->old, f) : 0U;
		}
	}
	for (unsigned int i = 0; i < ONRP_MAC_FT_TX_SLOTS; i++) {
		used |= ft->utx[i].busy && ft->utx[i].frame == f ? ft->utx[i].span : 0U;
	}
	/* 5.1.3: not into subslots the last-minute scan found busy. */
	return (used & m) != 0U ||
	       !mac_ft_lms_free(mac, ((1ULL << ft->win.part) - 1U) << mac_ft_win_dl(mac));
}

/* The MCS of an SDU of len octets: the lowest link's, or the least that
 * carries it in the part (the window's maximum came at the lowest when
 * it opened). */
static uint8_t tx_mcs(const struct onrp_mac *mac, size_t len)
{
	const struct onrp_mac_ft_win *w = &mac->ft->win;
	int over = (int)ONRP_MAC_HDR_LEN_RD_BROADCAST + (mac_sec_on(mac) ? 12 : 0) + 2;
	uint8_t m = UINT8_MAX;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (c->used && (c->win == ONRP_MAC_WIN_TOLD || c->win == ONRP_MAC_WIN_ADD)) {
			m = ONRP_MIN(m, mac_ft_link_mcs(mac, c));
		}
	}
	m = m != UINT8_MAX ? m : w->mcs;
	while (m < ONRP_MAX(mac->par.mcs, w->mcs) &&
	       onrp_phy_tbs_bytes(m, w->part) - over < (int)len) {
		m++;
	}
	return m;
}

/* The PDU of SDU q at mcs into the window's buffer: its length or < 0. */
static int build(struct onrp_mac *mac, const struct onrp_mac_win_sdu *q, uint8_t mcs)
{
	struct onrp_mac_ft_win *w = &mac->ft->win;
	bool sec = mac_sec_on(mac);
	size_t mic = sec ? ONRP_SEC_MIC_LEN : 0U;
	struct onrp_mac_pdu_builder b;
	uint16_t sn;
	uint32_t hpc;
	int err;

	if (onrp_sec_tx_next(&w->ctr, &sn, &hpc) != 0) {
		return -EOVERFLOW; /* the counter at its end (S1, sec.h) */
	}
	err = mac_updu_begin(mac, &b, w->buf, sizeof(w->buf), ONRP_MAC_LONG_ID_BROADCAST, sn, hpc,
			     sec);
	err = err < 0 ? err : onrp_mac_pdu_add_sdu(&b, ONRP_MAC_IE_UP_FLOW1, q->sdu, q->len);
	err = err < 0 ? err : mac_tb_fill_to(&b, mcs, mic, w->part);
	if (err < 0 || !sec) {
		return err < 0 ? err : (int)onrp_mac_pdu_len(&b);
	}

	const struct onrp_sec_iv iv = {
		.tx_id = mac->long_id, .rx_id = ONRP_MAC_LONG_ID_BROADCAST, .hpc = hpc,
		.psn = sn & ONRP_MAC_SN_MAX,
	};

	return onrp_sec_seal(mac_keys_seal(mac, NULL), &iv, w->buf, onrp_mac_pdu_len(&b),
			     sizeof(w->buf));
}

void mac_ft_win_due(struct onrp_mac *mac, uint64_t now, uint32_t f)
{
	struct onrp_mac_ft_win *w = &mac->ft->win;
	uint64_t t = mac_ft_frame_time(mac, f) + (uint64_t)mac_ft_win_dl(mac) * S;
	int ix = head(w);
	uint8_t mcs;
	int len;

	if (mac_ft_win_next(mac) > f) {
		return;
	}
	w->next = f + 1U;
	if (t < mac_earliest(mac, now, ONRP_PHY_OP_TX)) {
		return; /* woken too late for this one: the next frame */
	}
	if (taken(mac, f)) {
		w->skipped++;
		return;
	}
	mcs = tx_mcs(mac, w->q[ix].len);
	len = build(mac, &w->q[ix], mcs);
	if (len < 0) {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_ERR, "broadcast window: PDU not built (%d)", len);
		return;
	}
	w->tx_seq = (w->tx_seq + 1U) & (MAC_WIN_SEQ - 1U);

	const struct onrp_phy_tx tx = {
		.start_time = t,
		.handle = MAC_HANDLE(mac, MAC_H_FT_TX, MAC_WIN_SEQ | w->tx_seq),
		.carrier = mac_ft_carrier(mac, f),
		.mcs = mcs,
		.tx_power = mac->par.tx_power_code,
		.hdr = ONRP_PHY_HDR_T1, /* 6.2.1: no Receiver Identity */
		.data = w->buf,
		.len = (uint16_t)len,
	};

	if (onrp_phy_tx(mac->env->phy, &tx) != 0) {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "broadcast window: TX in frame %u refused",
			(unsigned int)f);
		return;
	}
	w->tx_open = true;
	w->tx_frame = f;
	w->tx_ix = (uint8_t)ix;
}

void mac_ft_win_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_ft_win *w = &mac->ft->win;
	struct onrp_mac_win_sdu *q = &w->q[w->tx_ix];

	if (evt->type != ONRP_PHY_EVT_OP_DONE || !w->tx_open ||
	    MAC_H_SEQ(evt->handle) != (MAC_WIN_SEQ | w->tx_seq)) {
		return;
	}
	w->tx_open = false;
	if (evt->result != ONRP_PHY_OK) {
		mac->stats.tx_err++; /* it waits for the next frame */
		mac_log(mac, ONRP_MAC_LOG_WRN, "broadcast window: TX %s",
			onrp_phy_result_str(evt->result));
	} else if (q->used) {
		q->used = false;
		w->sent++;
		indicate(mac, q->handle, true);
	}
	if (mac->running && mac->state == ONRP_MAC_STATE_BEACON) {
		mac_ft_arm(mac);
	}
}
