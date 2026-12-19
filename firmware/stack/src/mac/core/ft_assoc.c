// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: an Association Request from the door and its answer
 * (TS 103 636-4 5.8.5; doc/stack/mac.org "Association response").
 *
 *  1. Opened (updu.c): MIC wrong, foreign key, no keys -> dropped
 *     (5.9.1.2). A plain request while security.mode is 1 is a pledge's
 *    : taken as a join link — no MAC security, only the join
 *     traffic passes (the data service), released after
 *     join.pledge_time_s — while fewer than join.max_pledges are there,
 *     joining open or closed (J1, K2: a member that missed a key change
 *     comes back so, pledge_ok()); else, and always for the Long RD ID of
 *     a secured child (nobody downgrades it), a plain reject "non-secured
 *     association requests not accepted" (S1). The exact (HPC, SN) of the last request
 *     accepted from that Long RD ID again -> a replay, dropped.
 *  2. Checks, first failing one is the reject cause (Table 6.4.2.5-2):
 *     no RD Capability IE -> other; Beacon Nonce not one of the last
 *     ONRP_MAC_NONCES -> security error (5.8.5); its Short RD ID with
 *     another Long RD ID -> Short RD ID conflict (rejectTime 0: it picks
 *     a new one, 4.2.3.3); child table full -> no HW capacity; no free
 *     block position -> no radio capacity. A known child keeps its
 *     allocation (re-association).
 *  3. The answer in the response window — within one frame of the
 *     request (format 001, 6.4.3.4) — at the first free block:
 *     Association Response, RD Capability, Association Control (CB_M 1,
 *     ULPeriod from keepalive.ul_period_s, DLdataReception 0), Resource
 *     Allocation (R1, accepted only), Access Token = Association Nonce
 *     (the request's HPC); One time HPC from the child's link counter
 *     (rejects: a counter of their own).
 *  4. Its airtime (airtime.c): the network app's profile for
 *     its Power Const and FT Mode (6.4.2.4) decides its link. Repetition
 *     0: no Resource Allocation IE, random access only, CB_M 0 — it keeps
 *     following the Cluster Beacons (T2 needs uplinks on an
 *     allocation). The OpenNR+ airtime IE in every accepted response
 *     (<onrp/mac/ie.h>): its length, listen_every, whether it always
 *     listens — then its DL goes at once (ft_ra.c) — and its MCS, the
 *     network's; a PT whose RD Capability names a lower Max
 *     MCS is rejected ("no radio capacity", impl.).
 */

#include <errno.h>

#include <onrp/mac.h>
#include <onrp/util.h>

#include "data_priv.h"

static bool nonce_ok(const struct onrp_mac *mac, const struct mac_updu *u)
{
	if (!u->has_token) {
		return false;
	}
	for (unsigned int i = 0; i < ONRP_MAC_NONCES; i++) {
		if (mac->ft->nonce[i] == u->token) {
			return true;
		}
	}
	return false;
}

/* A plain request in a secured network: is there room for a pledge? Also
 * while joining is closed (J1, K2): a member that missed a key
 * change comes back this way — its parent cannot tell it from a stranger,
 * the join server does. A pledge new to the network asks only an FT that
 * announces joining (pt_select.c); the link carries the join only
 * (NET_RX_JOIN), join.max_pledges bounds them, join.pledge_time_s ends
 * each. */
static bool pledge_ok(struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	unsigned int n = 0;

	if (c != NULL) {
		return c->sec == ONRP_MAC_LINK_PLAIN; /* it is one already */
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		n += mac->ft->child[i].used && mac->ft->child[i].sec == ONRP_MAC_LINK_PLAIN;
	}
	return n < mac->cfg.join.max_pledges;
}

static void reject(struct mac_ft_verdict *v, uint8_t cause, uint8_t timer)
{
	v->ok = false;
	v->cause = cause;
	v->timer = timer;
}

static void judge(struct onrp_mac *mac, const struct mac_updu *u, uint16_t tx_short,
		  struct onrp_mac_child *c, uint32_t req, uint32_t frame, struct mac_ft_verdict *v)
{
	const struct onrp_mac_child *other = mac_ft_child_by_short(mac, tx_short);
	uint8_t t = mac->par.reject_timer_code;

	v->ok = true;
	v->sec = u->secured;
	const struct onrp_airtime_who who = {
		.long_id = u->hdr.tx_addr,
		.power_const = u->req.power_const,
		.ft_mode = u->req.ft_mode,
		.pledge = mac_sec_on(mac) && !u->secured,
		.can_route = u->has_cap && u->cap.op_modes == ONRP_MAC_OP_FT_PT,
	};

	const struct mac_frames avoid = mac_ft_router_beacons(mac, u, req);

	v->cb_phase = avoid.phase;
	v->cb_period = avoid.period;
	v->cb_n = avoid.n;

	mac_airtime_link(mac, &who, &v->pol, &v->lk);
	if (mac_sec_on(mac) && !u->secured && !pledge_ok(mac, c)) {
		reject(v, ONRP_MAC_REJECT_NON_SECURED, t);
	} else if (!u->has_cap) {
		reject(v, ONRP_MAC_REJECT_OTHER, t); /* 6.4.2.4: it must follow */
	} else if (u->cap.phy.max_mcs < mac_sig_mcs(mac)) {
		/* It cannot take the signalling MCS (impl.; its own highest
		 * bounds its link). */
		reject(v, ONRP_MAC_REJECT_NO_RADIO_CAPACITY, t);
	} else if (!nonce_ok(mac, u)) {
		reject(v, ONRP_MAC_REJECT_SECURITY_ERROR, t);
	} else if (mac_ft_route_refuses(mac, c, u->hdr.tx_addr)) {
		reject(v, ONRP_MAC_REJECT_OTHER, t); /* rule L1 */
	} else if (other != NULL && other->long_id != u->hdr.tx_addr) {
		reject(v, ONRP_MAC_REJECT_SHORT_ID_CONFLICT, 0);
	} else if (c != NULL && c->alloc.valid && c->pol == v->pol &&
		   mac_airtime_same(&c->lk, &v->lk) && !mac_ft_alloc_meets(&c->alloc, &avoid)) {
		/* Re-association, its link unchanged: the same place, named by
		 * its next occurrence (an SFN value names one within 255
		 * frames). */
		v->alloc = c->alloc;
		v->alloc.first = mac_alloc_next(&c->alloc, frame + 1U);
	} else if (c == NULL && mac_ft_child_count(mac) >= (int)mac_ft_children_max(mac)) {
		reject(v, ONRP_MAC_REJECT_NO_HW_CAPACITY, t);
	} else if (v->lk.repetition == 0) {
		/* Random access only: no allocation. */
		v->alloc = (struct onrp_mac_alloc){.part = v->lk.length};
	} else if (mac_ft_alloc_pick(mac, u->hdr.tx_addr, &v->lk, frame, c, &avoid, 0, &v->alloc) !=
		   0) {
		reject(v, ONRP_MAC_REJECT_NO_RADIO_CAPACITY, t);
	}
}

static void take(struct onrp_mac *mac, struct onrp_mac_child *c, const struct mac_updu *u,
		 const struct onrp_phy_rx_info *rx, const struct mac_ft_verdict *vd)
{
	uint8_t sec = u->secured ? ONRP_MAC_LINK_MODE1 : ONRP_MAC_LINK_PLAIN;

	/* join.pledge_time_s runs from the first association as a pledge:
	 * asking again does not extend it. */
	if (!c->used || (c->sec == ONRP_MAC_LINK_PLAIN) != (sec == ONRP_MAC_LINK_PLAIN)) {
		c->since = rx->stf_time;
	}
	/* Its link's highest MCS: its own, the network's (link adaptation). */
	c->mcs_max = (uint8_t)ONRP_MIN(u->cap.phy.max_mcs, mac->par.mcs);
	c->used = true;
	c->long_id = u->hdr.tx_addr;
	c->short_id = rx->plcf.transmitter_id;
	c->power_const = u->req.power_const;
	c->ft_mode = u->req.ft_mode;
	c->pol = vd->pol;
	c->lk = vd->lk;
	c->alloc = vd->alloc;
	c->moving = false;
	c->cb_phase = vd->cb_phase;
	c->cb_period = (uint16_t)vd->cb_period;
	c->cb_n = (uint8_t)vd->cb_n;
	c->sec = sec;
	c->last_seen = rx->stf_time;
	c->rssi_2 = rx->rssi_2;
	c->snr = rx->snr;
	c->req_hpc = u->hpc;
	c->req_psn = u->hdr.sn;
	mac_ft_route_take(mac, c, u); /* E1 */
}

static void request(struct onrp_mac *mac, const struct mac_updu *u,
		    const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_child *c = mac_ft_child_find(mac, u->hdr.tx_addr);
	uint8_t d = onrp_phy_harq_delay(mac->env->phy);
	/* 5.3.4 / 6.4.3.4: the window opens at n + D + 1 of our grid and
	 * lasts one frame for a format 001 request. */
	/* The grid from the frame it came in (a router's drifts). */
	uint64_t grid = mac_ft_frame_time(mac, mac_ft_frame_of(mac, rx->stf_time));
	uint64_t open = onrp_phy_harq_resp_time(rx->stf_time, rx->plcf.subslots, grid, d);
	uint64_t from = ONRP_MAX(open, mac_earliest(mac, mac_now(mac), ONRP_PHY_OP_TX));
	uint8_t need = (uint8_t)onrp_phy_subslots_for(mac_sig_mcs(mac), ONRP_MAC_PDU_MAX);
	uint8_t pdu[ONRP_MAC_TB_MAX];
	struct mac_ft_verdict vd;
	uint32_t f;
	uint8_t blk;

	mac->stats.assoc_req++;
	if (c != NULL && u->secured && c->req_hpc == u->hpc && c->req_psn == u->hdr.sn) {
		mac->stats.replay++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "request from 0x%08x: replay, dropped",
			(unsigned int)u->hdr.tx_addr);
		return;
	}
	if (!mac_ft_utx_slot(mac, from, open + ONRP_PHY_FRAME_TICKS, need, &f, &blk)) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "request from 0x%08x: no slot to answer in",
			(unsigned int)u->hdr.tx_addr);
		return;
	}
	judge(mac, u, rx->plcf.transmitter_id, c, mac_ft_frame_of(mac, rx->stf_time), f, &vd);
	if (vd.ok && c == NULL && (c = mac_ft_child_new(mac)) == NULL) {
		reject(&vd, ONRP_MAC_REJECT_NO_HW_CAPACITY, mac->par.reject_timer_code);
	}

	int len = mac_ft_assoc_resp_build(mac, u, &vd, vd.ok ? &c->tx : &mac->ft->anon_tx, pdu,
					  sizeof(pdu));
	int err = len < 0 ? len
			  : mac_ft_utx_send(mac, MAC_UTX_RESP, u->hdr.tx_addr, rx->plcf.transmitter_id,
					    pdu, (uint16_t)len, mac_sig_mcs(mac), f, blk,
					    mac_fmap_ul(&mac->ft->fm, blk));

	if (err) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "response to 0x%08x: not sent (%d)",
			(unsigned int)u->hdr.tx_addr, err);
		if (vd.ok && c != NULL && !c->used) {
			mac_ft_child_free(mac, c);
		}
		return;
	}

	struct onrp_mac_assoc_ind a = {
		.event = vd.ok ? ONRP_MAC_ASSOC_ACCEPTED : ONRP_MAC_ASSOC_REJECTED,
		.peer_long_id = u->hdr.tx_addr,
		.peer_short_id = rx->plcf.transmitter_id,
		.cause = vd.cause,
		.power_const = u->req.power_const,
		.ft_mode = u->req.ft_mode,
		.setup_cause = u->req.setup_cause,
		.profile = vd.pol->name,
		.link = vd.lk,
		.rssi_2 = rx->rssi_2,
	};

	if (vd.ok) {
		struct onrp_mac_child_info ci;
		bool had = c->used;

		take(mac, c, u, rx, &vd);
		mac_ft_data_begin(mac, c, f); /* Its occurrences, the first answer */
		/* A child we had (a change of its operating mode, E1): it goes
		 * on with the link HPC it has, our side began anew — it sets the
		 * link up again when asked (5.9.1.3; impl.). */
		c->d.hpc_req = had && mac_link_sec(mac, c);
		mac->stats.assoc_ok++;
		mac_ft_child_info(mac, c, &ci);
		a.alloc = ci.alloc;
		a.pledge = !mac_link_sec(mac, c) && mac_sec_on(mac);
	} else {
		int32_t s = 0;

		(void)onrp_mac_code_value(ONRP_MAC_CODE_REJECT_TIMER_S, vd.timer, &s);
		a.reject_time_s = (uint16_t)s;
		mac->stats.assoc_rej++;
	}
	mac_assoc_indicate(mac, &a);
}

void mac_ft_assoc_on_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx)
{
	struct mac_updu u;
	int err;

	if (rx->truncated || rx->plcf.type != ONRP_PHY_PLCF_TYPE_2) {
		mac->stats.rx_bad++;
		return;
	}
	err = mac_updu_open(mac, rx->data, rx->len, &u);
	if (err == -EACCES && u.hdr.sec == ONRP_MAC_SEC_NONE && (u.has_req || u.has_rel)) {
		mac->stats.rx++;
		if (u.has_rel) {
			mac_ft_child_release_rx(mac, &u); /* a pledge's */
		} else {
			request(mac, &u, rx); /* a pledge, or rejected: non-secured (S1) */
		}
		return;
	}
	if (err == -EBADMSG || err == -EACCES) {
		mac->stats.sec_err++;
		return;
	}
	if (err) {
		mac->stats.rx_bad++;
		return;
	}
	mac->stats.rx++;
	if (u.has_rel) {
		mac_ft_child_release_rx(mac, &u);
	} else if (u.has_req) {
		request(mac, &u, rx);
	}
}
