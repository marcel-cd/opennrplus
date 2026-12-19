// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the update's DL transport blocks in the transfer slot
 * (rule O1; <onrp/mac/xfer.h>, doc/stack/mac.org "The update's
 * airtime"). Part of the stack, no configuration (not C2).
 *
 *  - A TB as long as the slot's DL part (ft_xfer.c), its one SDU written
 *    in place by the caller's fill (the node: a Block Transfer as a complete
 *    DLC PDU, no TX buffer between), sealed as every DL TB of the link
 *    (dpdu.c, S1), at the link's MCS.
 *  - HARQ processes 1 and 2 (TS 103 636-4 5.5; the link's own DL TBs keep
 *    process 0, ft_dl.c): the answer to each uplink in the slot carries
 *    the next one while the other waits for its feedback in the next
 *    uplink, so a TB goes in every frame where one process would send in
 *    every second (impl.). NDI per process, RV 0, 2, 3, 1 (5.5.1).
 *  - Feedback: the uplink after a TB names its process (format 1); an
 *    uplink without it is a NACK of every TB sent before it (5.5.1: in
 *    the next packet); a TB sent again counts against harq.max_retx only
 *    for NACKs heard (a frame the FT kept for itself is no failure of the
 *    link), at most harq.max_retx + 4 transmissions; then it is lost: the
 *    update asks for its block again.
 *  - The link's own DL TB goes first: the responder (ft_resp.c) hands
 *    this one out only when the link's answer carries no TB of its own.
 *  - A TB sealed in another link security state is not sent again: its
 *    process takes a new one (the update asks again for that block).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define XPUB_VALID 0x80000000U
#define XTX_MAX_TX 4U /* transmissions beyond harq.max_retx (frames the FT skipped) */

static uint8_t *tb_of(struct onrp_mac *mac, unsigned int q)
{
	return mac->ft->xtx.buf + (size_t)q * mac->ft->xtx.cap;
}

void mac_ft_xtx_reset(struct onrp_mac *mac)
{
	struct onrp_mac_ft_xtx *x = &mac->ft->xtx;

	mac_st(&x->pub, 0);
	x->ix = -1;
	memset(x->p, 0, sizeof(x->p));
}

void mac_ft_xtx_end(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	struct onrp_mac_ft_xtx *x = &mac->ft->xtx;

	if (x->ix == mac_ft_child_ix(mac, c)) {
		mac_st(&x->pub, 0);
		x->ix = -1;
		for (unsigned int q = 0; q < ONRP_MAC_XFER_PROCS; q++) {
			x->p[q].st = MAC_XP_FREE; /* not delivered: asked for again */
		}
	}
}

struct fill_ctx {
	struct onrp_mac *mac;
	uint32_t child;
	int n;
};

static int fill(void *ctx, uint8_t *dst, size_t cap)
{
	struct fill_ctx *f = ctx;
	struct onrp_mac_ft_xtx *x = &f->mac->ft->xtx;

	f->n = x->fill != NULL ? x->fill(x->fill_ctx, f->child, dst, cap) : 0;
	return f->n;
}

/* A new TB on process q: 0, or < 0 (nothing to send now). */
static int build(struct onrp_mac *mac, struct onrp_mac_child *c, unsigned int q)
{
	struct onrp_mac_child_data *d = &c->d;
	struct onrp_mac_ft_xp *p = &mac->ft->xtx.p[q];
	const struct onrp_mac_ft_xg *g = &mac->ft->xg;
	uint8_t ceil = (uint8_t)ONRP_MAX(c->mcs_max, mac_sig_mcs(mac));
	uint8_t mcs = mac_la_pick(&d->la, mac_la_floor(mac, true, c->alloc.part, ceil), ceil);
	int tbs = onrp_phy_tbs_bytes(mcs, g->dlen);
	struct fill_ctx fc = {.mac = mac, .child = c->long_id};
	uint16_t sn;
	uint32_t hpc;

	/* Not before the link HPC (S1: the short header), nor while it says
	 * "memory full" (H1). */
	if ((mac_link_sec(mac, c) && !d->link) || d->held || tbs <= 0 ||
	    (size_t)tbs > mac->ft->xtx.cap) {
		return -EAGAIN;
	}

	const struct mac_dpdu_tx in = {
		.hdr = MAC_DH_DATA,
		.mcs = mcs,
		.plain = !mac_link_sec(mac, c),
		.peer = c->long_id,
		.t2 = d->t2_valid,
		.t2_sn = d->t2_sn,
		.t2_rv = d->t2_rv,
		.t2_ticks = d->t2_corr,
		.subslots = g->dlen,
		.key_pref = d->key_pref,
		.fill = fill,
		.fill_ctx = &fc,
		.fill_max = (size_t)mac_dpdu_room_long(mac, mcs, MAC_DH_DATA, d->t2_valid, g->dlen),
	};
	int len = mac_dpdu_build(mac, &c->tx, &in, tb_of(mac, q), mac->ft->xtx.cap, &sn, &hpc);

	if (len <= 0) {
		return len < 0 ? len : -EAGAIN;
	}
	*p = (struct onrp_mac_ft_xp){.st = MAC_XP_READY, .ndi = (uint8_t)(p->ndi ^ 1U), .mcs = mcs,
				     .epoch = d->epoch, .len = (uint16_t)len,
				     .sdu = (uint16_t)fc.n};
	return 0;
}

static void publish(struct onrp_mac *mac, struct onrp_mac_child *c, unsigned int q)
{
	struct onrp_mac_ft_xtx *x = &mac->ft->xtx;
	struct onrp_mac_ft_xp *p = &x->p[q];
	int ix = mac_ft_child_ix(mac, c);

	mac_st(&x->pub, 0);
	x->ctr = (x->ctr + 1U) & 0x1FFFFU;
	/* seq: counter << 7 | 1 << 6 (the transfer's) | child << 1 | process. */
	p->handle = MAC_HANDLE(mac, MAC_H_FT_RESP,
			       (x->ctr << 7) | (1U << 6) | ((uint32_t)ix << 1) | q);
	x->r = (struct onrp_mac_ft_xr){
		.handle = p->handle,
		.len = p->len,
		.carrier = mac->ft->mv_on ? mac_ft_carrier(mac, c->d.move_ref) : mac->ft->carrier,
		.mcs = p->mcs,
		.tx_power = mac->par.tx_power_code,
		.harq = {.process = (uint8_t)(1U + q), .ndi = p->ndi, .rv = mac_rv(p->tx)},
	};
	mac_st(&x->pub, XPUB_VALID | ((uint32_t)ix << 8) | q);
}

void mac_ft_xtx_prepare(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	struct onrp_mac_ft_xtx *x = &mac->ft->xtx;
	int ix = mac_ft_child_ix(mac, c);
	int pick = -1;

	if (c->xfer != ONRP_MAC_XFER_TOLD || !c->xa.valid || x->buf == NULL || x->fill == NULL) {
		mac_ft_xtx_end(mac, c);
		return;
	}
	if (x->ix != ix) {
		if (x->ix >= 0) {
			return; /* another child's (one at a time) */
		}
		mac_ft_xtx_reset(mac);
		x->ix = (int8_t)ix;
	}
	if ((mac_ld(&x->pub) & XPUB_VALID) != 0U) {
		return; /* one waits for the next uplink */
	}
	for (unsigned int q = 0; q < ONRP_MAC_XFER_PROCS; q++) {
		struct onrp_mac_ft_xp *p = &x->p[q];

		if (p->st == MAC_XP_READY && p->epoch != c->d.epoch) {
			p->st = MAC_XP_FREE; /* sealed for another link state */
		}
		if (p->st == MAC_XP_READY) {
			pick = (int)q; /* again first */
			break;
		}
	}
	for (unsigned int q = 0; pick < 0 && q < ONRP_MAC_XFER_PROCS; q++) {
		if (x->p[q].st == MAC_XP_FREE && build(mac, c, q) == 0) {
			pick = (int)q;
		}
	}
	if (pick >= 0) {
		publish(mac, c, (unsigned int)pick);
	}
}

static void done(struct onrp_mac *mac, struct onrp_mac_child *c, struct onrp_mac_ft_xp *p,
		 bool ok)
{
	struct onrp_mac_ft_xtx *x = &mac->ft->xtx;

	if (ok) {
		x->acked++;
		x->octets += p->sdu;
	} else {
		x->lost++;
		mac_log(mac, ONRP_MAC_LOG_DBG, "transfer TB to 0x%08x lost after %u",
			(unsigned int)c->long_id, p->tx);
	}
	/* Link adaptation: a TB sent again only for want of feedback (a frame the FT kept
	 * for itself) is no failure of the link. */
	mac_la_result(&c->d.la, ok && p->bad == 0U);
	p->st = MAC_XP_FREE;
}

static void nack(struct onrp_mac *mac, struct onrp_mac_child *c, struct onrp_mac_ft_xp *p,
		 bool heard)
{
	uint8_t max = mac->cfg.harq.max_retx;

	p->bad = (uint8_t)(p->bad + heard);
	if (p->bad > max || p->tx > max + XTX_MAX_TX) {
		done(mac, c, p, false);
	} else {
		p->st = MAC_XP_READY; /* again, with the next RV */
	}
}

void mac_ft_xtx_feedback(struct onrp_mac *mac, struct onrp_mac_child *c, uint8_t proc, bool ack,
			 uint32_t f)
{
	struct onrp_mac_ft_xtx *x = &mac->ft->xtx;

	if (x->ix != mac_ft_child_ix(mac, c)) {
		return;
	}
	if (proc >= 1U && proc <= ONRP_MAC_XFER_PROCS && x->p[proc - 1U].st == MAC_XP_SENT) {
		struct onrp_mac_ft_xp *p = &x->p[proc - 1U];

		if (ack) {
			done(mac, c, p, true);
		} else {
			nack(mac, c, p, true);
		}
	}
	/* 5.5.1: feedback in the next packet; none for a TB sent before this
	 * uplink: not received. */
	for (unsigned int q = 0; q < ONRP_MAC_XFER_PROCS; q++) {
		if (x->p[q].st == MAC_XP_SENT && x->p[q].sent_frame < f) {
			nack(mac, c, &x->p[q], false);
		}
	}
}

void mac_ft_xtx_taken(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f)
{
	struct onrp_mac_ft_xtx *x = &mac->ft->xtx;
	uint32_t t = mac_ld(&x->taken);

	if (t == 0U || t == x->seen || x->ix != mac_ft_child_ix(mac, c)) {
		return;
	}
	x->seen = t;
	for (unsigned int q = 0; q < ONRP_MAC_XFER_PROCS; q++) {
		struct onrp_mac_ft_xp *p = &x->p[q];

		if (p->handle == t && p->st == MAC_XP_READY) {
			x->tbs += p->tx == 0U;
			x->retx += p->tx != 0U;
			p->tx++;
			p->st = MAC_XP_SENT; /* on air: its feedback in the next uplink */
			p->sent_frame = f;
			mac_st(&x->pub, 0);
		}
	}
}

bool mac_ft_xtx_respond(struct onrp_mac *mac, int ix, struct onrp_phy_tx *resp)
{
	struct onrp_mac_ft_xtx *x = &mac->ft->xtx;
	uint32_t w = mac_ld(&x->pub);

	if ((w & XPUB_VALID) == 0U || (int)((w >> 8) & 0x1FU) != ix) {
		return false;
	}
	resp->handle = x->r.handle;
	resp->carrier = x->r.carrier;
	resp->mcs = x->r.mcs;
	resp->tx_power = x->r.tx_power;
	resp->hdr = ONRP_PHY_HDR_T2_HARQ; /* the child answers in its next uplink */
	resp->harq = x->r.harq;
	resp->data = tb_of(mac, w & 1U);
	resp->len = x->r.len;
	mac_st(&x->taken, x->r.handle);
	return true;
}

void mac_ft_xtx_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_ft_xtx *x = &mac->ft->xtx;

	for (unsigned int q = 0; q < ONRP_MAC_XFER_PROCS; q++) {
		struct onrp_mac_ft_xp *p = &x->p[q];

		if (p->handle != evt->handle || p->st != MAC_XP_SENT) {
			continue;
		}
		if (mac_ran(evt->result)) {
			mac->stats.data.resp++;
			return;
		}
		mac->stats.tx_err++;
		p->tx--; /* never on air: again as it was */
		x->tbs -= p->tx == 0U;
		x->retx -= p->tx != 0U;
		p->st = MAC_XP_READY;
	}
}
