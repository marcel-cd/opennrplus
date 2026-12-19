// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the answer to a child's uplink through the HARQ fast
 * path (TS 103 636-4 5.5.1: at subslot n + D + 1, the block's DL part;
 * contract: onrp/phy/harq.h). doc/stack/mac.org "T2 implementation":
 *
 *  - The PDU is built and sealed in thread context before the uplink
 *    arrives (MAC security mode 1, no AES in the interrupt): after the
 *    child joined, after each of its uplinks, when DL data or the link
 *    state changes. So the T2 correction it carries is the one measured
 *    on the child's previous decoded uplink, tagged with that uplink's
 *    MAC SN and RV (onrp/mac/ie.h).
 *  - Content: the child's DL TB if one is ready (PLCF format 000 with
 *    the DL HARQ process: the child answers in its next UL), else a
 *    control PDU (format 001): header by link state (dpdu.c), T2.
 *  - Double buffer per child: the thread writes the one not published,
 *    then publishes it with one atomic store (bit 31 valid, bit 16 the
 *    buffer, bits 0-15 the child's Short RD ID). The responder only
 *    reads the published one and stores the handle it handed out; the
 *    backend copies the PDU before the responder returns.
 * The radio sets ACK / NACK in the feedback of the response (format 1
 * for the child's process) from the uplink's payload CRC.
 */

#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define PUB_VALID 0x80000000U
#define PUB_IX(w) (((w) >> 16) & 1U)

int mac_ft_child_ix(const struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	return (int)(c - mac->ft->child);
}

/* Interrupt context (nrf91: the modem IPC ISR): no lock, no PHY call. */
bool mac_ft_harq_responder(struct onrp_phy *phy, const struct onrp_phy_harq_req *req,
			   struct onrp_phy_tx *resp, void *user)
{
	struct onrp_mac *mac = user;

	(void)phy;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child_data *d = &mac->ft->child[i].d;
		uint32_t w = mac_ld(&d->pub);

		if ((w & PUB_VALID) == 0 || (uint16_t)w != req->plcf.transmitter_id) {
			continue;
		}

		const struct onrp_mac_resp *r = &d->resp[PUB_IX(w)];

		/* 5.5.1, n + D + 1: on its block, the block's DL part — where the
		 * child expects it. Taken from the reception's end, a child more
		 * than a GI (18.5 µs) late was answered a subslot late, into its
		 * router's other plans (simulator: a router that took a
		 * new parent's rate). Random access (the door): the PHY's time
		 * from the reception's end, as the sender computes it. */
		if (MAC_H_KIND(req->handle) == MAC_H_FT_UL && (MAC_H_SEQ(req->handle) & 0x1FU) == i) {
			resp->start_time = d->resp_at;
			/* In its transfer slot the update's TB, unless the
			 * link's answer carries a TB of its own (ft_xtx.c). */
			if (d->ul_x && r->dl_ix == MAC_NO_IX && mac_ft_xtx_respond(mac, (int)i, resp)) {
				resp->fb.info = (uint16_t)(mac_ld(&d->cqi_pub) & 0xFU);
				return true;
			}
		}
		resp->handle = r->handle;
		resp->carrier = r->carrier;
		resp->mcs = r->mcs;
		resp->tx_power = r->tx_power;
		resp->hdr = (enum onrp_phy_hdr)r->hdr;
		resp->harq = r->harq;
		/* Link adaptation: the CQI of its uplinks, in the feedback the radio
		 * writes for this one (Table 6.2.2-3). */
		resp->fb.info = (uint16_t)(mac_ld(&d->cqi_pub) & 0xFU);
		resp->data = r->buf;
		resp->len = r->len;
		mac_st(&d->taken, r->handle);
		return true;
	}
	return false;
}

/* The MCS of what goes to this child now, no new block started. */
uint8_t mac_ft_link_mcs(const struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	uint8_t ceil = (uint8_t)ONRP_MAX(c->mcs_max, mac_sig_mcs(mac));
	uint8_t part = c->lk.length != 0 ? c->lk.length : ONRP_MAC_PART_MIN;

	return mac_la_peek(&c->d.la, mac_la_floor(mac, true, part, ceil), ceil);
}

/* Which header the child's next PDU gets (S1, dpdu.c). */
uint8_t mac_ft_hdr_kind(const struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	if (!mac_link_sec(mac, c)) {
		return MAC_DH_DATA;
	}
	if (c->d.hpc_req) {
		return MAC_DH_HPC_REQ; /* 5.9.1.3: IV synchronisation error */
	}
	return c->d.link ? MAC_DH_DATA : MAC_DH_ONE_TIME;
}

static int control(struct onrp_mac *mac, struct onrp_mac_child *c, struct onrp_mac_resp *r)
{
	const struct onrp_mac_child_data *d = &c->d;
	struct onrp_mac_route_ie ch;
	struct onrp_mac_ie_val alloc, cb, rach;
	struct onrp_mac_alloc next = c->alloc;
	/* F1: the cell's next channel, for a child that hears no beacons — a
	 * Cluster Beacon message by unicast (6.4.2.3), the Random Access
	 * Resource IE after it as always. The answer goes in frame move_ref,
	 * in its block's DL part. */
	uint32_t off_us = (uint32_t)mac_alloc_dl(&mac->ft->fm, &c->alloc) * 10000U /
			  ONRP_PHY_SUBSLOTS_PER_FRAME;
	bool mv = mac->ft->mv_on && d->move_ref < mac->ft->mv_frame;

	if (mv) {
		mac_ft_cb_ie(mac, d->move_ref, off_us, &cb);
		mac_ft_rach_ie(mac, d->move_ref, &rach);
	}
	r->mv = mv;

	mac_ft_route_channels(mac, &ch);
	ch.need = c->route_for != 0U; /* made for a node that asked (E1) */
	if (c->moving) {
		/* A move: its new slot, named by its first occurrence after
		 * the frame this answer goes in (an SFN value names one within
		 * 255 frames, ft_occ.c). */
		next.first = mac_alloc_next(&c->alloc, d->move_ref + 1U);
		c->d.move_first = next.first;
		mac_alloc_ie(&next, &mac->ft->fm, &alloc);
	}

	/* The CDD's number, to this child alone: no beacon carries it (C1).
	 * A child learns a new one here, at its next uplink. */
	const struct onrp_mac_route_info ri = {
		.sink_addr = mac->ft->route_sink,
		.route_cost = (uint8_t)mac->ft->route_cost,
		.app_seq = mac->ft->app_seq,
	};
	const struct mac_dpdu_tx in = {
		.hdr = mac_ft_hdr_kind(mac, c),
		.mcs = mac_ft_link_mcs(mac, c),
		.plain = !mac_link_sec(mac, c),
		.peer = c->long_id,
		.t2 = d->t2_valid,
		.t2_sn = d->t2_sn,
		.t2_rv = d->t2_rv,
		.t2_ticks = d->t2_corr,
		.route = mac_ft_route_ie(c), /* E1: until it says FT Mode */
		.route_ch = &ch,
		.mem_full = mac->ft->mem_full, /* H1 */
		.route_info = mac->ft->route_sink != 0U && mac_link_sec(mac, c) ? &ri : NULL,
		.alloc = c->moving ? &alloc : NULL,
		.cb = mv ? &cb : NULL,
		.cb_rach = mv ? &rach : NULL,
		.subslots = c->alloc.part,
		.key_pref = d->key_pref,
	};
	uint16_t sn;
	uint32_t hpc;
	int len = mac_dpdu_build(mac, &c->tx, &in, r->buf, sizeof(r->buf), &sn, &hpc);

	r->hdr = ONRP_PHY_HDR_T2_NO_HARQ;
	r->harq = (struct onrp_phy_harq){0};
	r->mcs = in.mcs;
	return len;
}

void mac_ft_resp_prepare(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	struct onrp_mac_child_data *d = &c->d;
	uint32_t pub = mac_ld(&d->pub);
	uint8_t b = (pub & PUB_VALID) != 0 ? (uint8_t)(PUB_IX(pub) ^ 1U) : 0U;
	struct onrp_mac_resp *r = &d->resp[b];
	int ix = mac_ft_child_ix(mac, c);
	int len = -1;

	if (!c->alloc.valid) {
		return; /* random access only: no uplink on an allocation */
	}
	r->dl_ix = MAC_NO_IX;
	/* A child that listens gets its DL at once instead (ft_ra.c) — not
	 * while it knows a transfer slot: then here, as every child. */
	r->mv = false;
	if (d->dl_state == MAC_DL_READY && d->dl_ix != MAC_NO_IX &&
	    (!c->lk.always_listen || mac_ft_xfer_knows(c)) &&
	    !c->moving && /* moving: the answer names the new slot first */
	    !mac_ft_chmove_first(mac, c)) { /* ... the cell's next channel (F1) */
		struct onrp_mac_sdu_q *e = &mac->ft->dlq[d->dl_ix];

		len = mac_ft_dl_build(mac, c, e);
		if (len > 0) {
			memcpy(r->buf, e->tb, (size_t)len);
			r->mcs = e->tb_mcs;
			r->hdr = ONRP_PHY_HDR_T2_HARQ;
			r->harq = (struct onrp_phy_harq){
				.process = MAC_DL_PROCESS, .ndi = d->dl_ndi, .rv = mac_rv(d->dl_tx)};
			r->dl_ix = d->dl_ix;
		}
	}
	if (r->dl_ix == MAC_NO_IX) {
		len = control(mac, c, r);
	}
	if (len < 0) {
		mac_log(mac, ONRP_MAC_LOG_ERR, "response for 0x%08x: build failed (%d)",
			(unsigned int)c->long_id, len);
		return; /* the published one stays */
	}
	r->len = (uint16_t)len;
	r->carrier = mac->ft->mv_on ? mac_ft_carrier(mac, d->move_ref) : mac->ft->carrier;
	r->tx_power = mac->par.tx_power_code;
	d->resp_ctr = (d->resp_ctr + 1U) & 0x1FFFFU;
	/* seq: counter << 7 | 0 << 6 (the link's; 1: the transfer's, ft_xtx.c)
	 * | child << 1 | buffer. */
	r->handle = MAC_HANDLE(mac, MAC_H_FT_RESP, (d->resp_ctr << 7) | ((uint32_t)ix << 1) | b);
	mac_st(&d->pub, PUB_VALID | ((uint32_t)b << 16) | c->short_id);
}

void mac_ft_resp_withdraw(struct onrp_mac_child *c)
{
	mac_st(&c->d.pub, 0);
}

void mac_ft_resp_taken(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	struct onrp_mac_child_data *d = &c->d;
	uint32_t t = mac_ld(&d->taken);

	if (t == 0 || t == d->seen) {
		return;
	}
	d->seen = t;

	const struct onrp_mac_resp *r = &d->resp[MAC_H_SEQ(t) & 1U];

	if (r->handle == t && r->mv && d->mv_told < UINT8_MAX) {
		d->mv_told++; /* it named the cell's next channel (F1) */
	}

	/* It carried the DL TB: on air now, feedback in the next UL. */
	if (r->handle == t && r->dl_ix != MAC_NO_IX && r->dl_ix == d->dl_ix &&
	    d->dl_state == MAC_DL_READY) {
		mac_ft_dl_sent(mac, c);
	}
}

void mac_ft_resp_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	uint32_t seq = MAC_H_SEQ(evt->handle);
	struct onrp_mac_child *c = &mac->ft->child[(seq >> 1) & 0x1FU];
	const struct onrp_mac_resp *r = &c->d.resp[seq & 1U];

	if (evt->type == ONRP_PHY_EVT_OP_DONE && (seq & (1U << 6)) != 0U) {
		mac_ft_xtx_on_evt(mac, evt); /* the update's TB */
		return;
	}
	if (evt->type != ONRP_PHY_EVT_OP_DONE || !c->used || r->handle != evt->handle) {
		return;
	}
	if (mac_ran(evt->result)) {
		mac->stats.data.resp++;
		return;
	}
	mac->stats.tx_err++;
	mac_log(mac, ONRP_MAC_LOG_DBG, "response to 0x%08x: %s", (unsigned int)c->long_id,
		onrp_phy_result_str(evt->result));
	if (r->dl_ix != MAC_NO_IX && r->dl_ix == c->d.dl_ix && c->d.dl_state == MAC_DL_SENT) {
		mac_ft_dl_unsent(mac, c);
		mac_ft_resp_prepare(mac, c);
	}
}
