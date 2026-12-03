// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: an Association Request from the door and its answer
 * (TS 103 636-4 5.8.5; doc/stack/mac.md "Association response").
 *
 *  1. Opened (updu.c): MIC wrong, foreign key, no keys -> dropped
 *     (5.9.1.2). A plain request while security.mode is 1 is a pledge's
 *     (4.3b): taken as a join link — no MAC security, only the join
 *     traffic passes (the data service), released after
 *     join.pledge_time_s — while joining is open (J1, 4.9, ft_join.c) and
 *     fewer than join.max_pledges are there (a pledge already there may
 *     associate again while closed); else, and always for the Long RD ID of a secured child (nobody
 *     downgrades it), a plain reject "non-secured association requests
 *     not accepted" (S1). The exact (HPC, SN) of the last request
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
 *  4. Its airtime (plan 4.7, airtime.c): the network app's policy for
 *     its Power Const and FT Mode (6.4.2.4) decides its link. Repetition
 *     0: no Resource Allocation IE, random access only, CB_M 0 — it keeps
 *     following the Cluster Beacons (T2 needs uplinks on an
 *     allocation). The OpenNR+ airtime IE in every accepted response
 *     (<onrp/mac/ie.h>): its length, listen_every, whether it always
 *     listens — then its DL goes at once (ft_ra.c) — and its MCS, the
 *     network's (plan 4.10); a PT whose RD Capability names a lower Max
 *     MCS is rejected ("no radio capacity", impl.).
 */

#include <errno.h>

#include <onrp/mac.h>
#include <onrp/util.h>

#include "data_priv.h"

struct verdict {
	bool ok;
	bool sec;       /* answer sealed (the request was) */
	uint8_t cause;
	uint8_t timer;  /* Reject Timer code */
	/* Its airtime policy and what that gives the link (plan 4.7). */
	const struct onrp_airtime_policy *pol;
	struct onrp_airtime_link lk;
	struct onrp_mac_alloc alloc;
};

static bool nonce_ok(const struct onrp_mac *mac, const struct mac_updu *u)
{
	if (!u->has_token) {
		return false;
	}
	for (unsigned int i = 0; i < ONRP_MAC_NONCES; i++) {
		if (mac->ft.nonce[i] == u->token) {
			return true;
		}
	}
	return false;
}

/* A plain request in a secured network: is joining open, is there room
 * for a pledge? */
static bool pledge_ok(struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	unsigned int n = 0;

	if (c != NULL) {
		return c->sec == ONRP_MAC_LINK_PLAIN; /* it is one already */
	}
	if (!mac_ft_join_on(mac, mac_now(mac))) {
		return false;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		n += mac->ft.child[i].used && mac->ft.child[i].sec == ONRP_MAC_LINK_PLAIN;
	}
	return n < mac->cfg.join.max_pledges;
}

static void reject(struct verdict *v, uint8_t cause, uint8_t timer)
{
	v->ok = false;
	v->cause = cause;
	v->timer = timer;
}

static void judge(struct onrp_mac *mac, const struct mac_updu *u, uint16_t tx_short,
		  struct onrp_mac_child *c, uint32_t frame, struct verdict *v)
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
	};

	mac_airtime_link(mac, &who, &v->pol, &v->lk);
	if (mac_sec_on(mac) && !u->secured && !pledge_ok(mac, c)) {
		reject(v, ONRP_MAC_REJECT_NON_SECURED, t);
	} else if (!u->has_cap) {
		reject(v, ONRP_MAC_REJECT_OTHER, t); /* 6.4.2.4: it must follow */
	} else if (u->cap.phy.max_mcs < mac->par.mcs) {
		/* Plan 4.10: it cannot take the network's MCS (impl.). */
		reject(v, ONRP_MAC_REJECT_NO_RADIO_CAPACITY, t);
	} else if (!nonce_ok(mac, u)) {
		reject(v, ONRP_MAC_REJECT_SECURITY_ERROR, t);
	} else if (other != NULL && other->long_id != u->hdr.tx_addr) {
		reject(v, ONRP_MAC_REJECT_SHORT_ID_CONFLICT, 0);
	} else if (c != NULL && c->alloc.valid && c->pol == v->pol &&
		   mac_airtime_same(&c->lk, &v->lk)) {
		/* Re-association, its link unchanged: the same place, named by
		 * its next occurrence (an SFN value names one within 255
		 * frames). */
		v->alloc = c->alloc;
		v->alloc.first = mac_alloc_next(&c->alloc, frame + 1U);
	} else if (c == NULL && mac_ft_child_count(mac) >= mac->cfg.assoc.max_children) {
		reject(v, ONRP_MAC_REJECT_NO_HW_CAPACITY, t);
	} else if (v->lk.repetition == 0) {
		/* Random access only: no allocation (4.7). */
		v->alloc = (struct onrp_mac_alloc){.part = v->lk.length};
	} else if (mac_ft_alloc_pick(mac, u->hdr.tx_addr, &v->lk, frame, c, &v->alloc) != 0) {
		reject(v, ONRP_MAC_REJECT_NO_RADIO_CAPACITY, t);
	}
}

static int add(struct onrp_mac_pdu_builder *b, const struct onrp_mac_ie_val *v, int err)
{
	return err < 0 ? err : onrp_mac_pdu_add(b, v);
}

/* The Association Response PDU. */
static int build(struct onrp_mac *mac, const struct mac_updu *u, const struct verdict *vd,
		 struct onrp_sec_tx_ctr *tx, uint8_t *buf, size_t cap)
{
	struct onrp_mac_pdu_builder b;
	struct onrp_mac_ie_val v = {.type = ONRP_MAC_IE_ASSOC_RESP};
	uint32_t peer = u->hdr.tx_addr;
	uint16_t sn;
	uint32_t hpc;

	onrp_sec_tx_next(tx, &sn, &hpc);

	int err = mac_updu_begin(mac, &b, buf, cap, peer, sn, hpc, vd->sec);

	/* 6.4.2.5: accepted with the request's HARQ configuration and all
	 * its flows; or rejected with cause and rejectTime. */
	v.assoc_resp.accepted = vd->ok;
	v.assoc_resp.n_flows = ONRP_MAC_FLOWS_ALL;
	v.assoc_resp.reject_cause = vd->cause;
	v.assoc_resp.reject_timer = vd->timer;
	err = add(&b, &v, err);
	mac_rd_cap_fill(mac, &v);
	err = add(&b, &v, err);
	/* 5.8.5, 6.4.3.18: no beacon monitoring needed (T2) — unless its
	 * link has no allocation (4.7); the FT's ULPeriod is binding. */
	v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ASSOC_CTRL};
	v.assoc_ctrl.cb_m = vd->lk.repetition != 0;
	v.assoc_ctrl.ul_period = mac->par.ul_period_code;
	err = add(&b, &v, err);
	if (vd->ok && vd->alloc.valid) {
		mac_alloc_ie(&vd->alloc, &mac->ft.fm, &v);
		err = add(&b, &v, err);
	}
	if (vd->ok) {
		v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ESCAPE,
					     .prop = ONRP_MAC_PROP_AIRTIME};
		v.airtime.length = vd->lk.length;
		v.airtime.listen_every = vd->lk.listen_every;
		v.airtime.always_listen = vd->lk.always_listen;
		v.airtime.mcs = mac->par.mcs; /* the network's (4.10) */
		err = add(&b, &v, err);
	}
	if (u->secured && u->has_token) {
		v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ACCESS_TOKEN};
		v.access_token.nonce = u->hpc; /* the Association Nonce (5.8.5) */
		err = add(&b, &v, err);
	}
	return err < 0 ? err : mac_updu_end(mac, &b, peer, sn, hpc, vd->sec);
}

static void take(struct onrp_mac *mac, struct onrp_mac_child *c, const struct mac_updu *u,
		 const struct onrp_phy_rx_info *rx, const struct verdict *vd)
{
	uint8_t sec = u->secured ? ONRP_MAC_LINK_MODE1 : ONRP_MAC_LINK_PLAIN;

	/* join.pledge_time_s runs from the first association as a pledge:
	 * asking again does not extend it. */
	if (!c->used || (c->sec == ONRP_MAC_LINK_PLAIN) != (sec == ONRP_MAC_LINK_PLAIN)) {
		c->since = rx->stf_time;
	}
	c->used = true;
	c->long_id = u->hdr.tx_addr;
	c->short_id = rx->plcf.transmitter_id;
	c->power_const = u->req.power_const;
	c->ft_mode = u->req.ft_mode;
	c->pol = vd->pol;
	c->lk = vd->lk;
	c->alloc = vd->alloc;
	c->sec = sec;
	c->last_seen = rx->stf_time;
	c->rssi_2 = rx->rssi_2;
	c->snr = rx->snr;
	c->req_hpc = u->hpc;
	c->req_psn = u->hdr.sn;
	(void)mac;
}

static void request(struct onrp_mac *mac, const struct mac_updu *u,
		    const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_child *c = mac_ft_child_find(mac, u->hdr.tx_addr);
	uint8_t d = onrp_phy_harq_delay(mac->env->phy);
	/* 5.3.4 / 6.4.3.4: the window opens at n + D + 1 of our grid and
	 * lasts one frame for a format 001 request. */
	uint64_t open = onrp_phy_harq_resp_time(rx->stf_time, rx->plcf.subslots, mac->ft.frame0, d);
	uint64_t from = ONRP_MAX(open, mac_earliest(mac, mac_now(mac), ONRP_PHY_OP_TX));
	uint8_t need = (uint8_t)onrp_phy_subslots_for(mac->par.mcs, ONRP_MAC_PDU_MAX);
	uint8_t pdu[ONRP_MAC_TB_MAX];
	struct verdict vd;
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
	judge(mac, u, rx->plcf.transmitter_id, c, f, &vd);
	if (vd.ok && c == NULL && (c = mac_ft_child_new(mac)) == NULL) {
		reject(&vd, ONRP_MAC_REJECT_NO_HW_CAPACITY, mac->par.reject_timer_code);
	}

	int len = build(mac, u, &vd, vd.ok ? &c->tx : &mac->ft.anon_tx, pdu, sizeof(pdu));
	int err = len < 0 ? len
			  : mac_ft_utx_send(mac, MAC_UTX_RESP, u->hdr.tx_addr, rx->plcf.transmitter_id,
					    pdu, (uint16_t)len, f, blk, mac_fmap_ul(&mac->ft.fm, blk));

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
		.policy = vd.pol->name,
		.link = vd.lk,
		.rssi_2 = rx->rssi_2,
	};

	if (vd.ok) {
		struct onrp_mac_child_info ci;

		take(mac, c, u, rx, &vd);
		mac_ft_data_begin(mac, c, f); /* 4.2f: its occurrences, the first answer */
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

/* Association Release from a child (5.8.6). */
static void release(struct onrp_mac *mac, const struct mac_updu *u)
{
	struct onrp_mac_child *c = mac_ft_child_find(mac, u->hdr.tx_addr);

	/* The child's link counter only goes up (S1): a release not newer
	 * than its request is a replay. */
	if (c == NULL || (u->secured && (((uint64_t)u->hpc << 12) | u->hdr.sn) <=
						(((uint64_t)c->req_hpc << 12) | c->req_psn))) {
		mac->stats.replay += c != NULL;
		return;
	}
	/* A plain release ends a join link only, never a secured one. */
	if (!u->secured && mac_link_sec(mac, c)) {
		mac->stats.sec_err++;
		return;
	}

	struct onrp_mac_assoc_ind a = {
		.event = ONRP_MAC_ASSOC_RELEASED,
		.peer_long_id = c->long_id,
		.peer_short_id = c->short_id,
		.cause = u->rel.cause,
		.by_peer = true,
		.power_const = c->power_const,
		.ft_mode = c->ft_mode,
	};

	mac->stats.releases++;
	mac_ft_child_free(mac, c);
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
			release(mac, &u); /* a pledge's (4.3b) */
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
		release(mac, &u);
	} else if (u.has_req) {
		request(mac, &u, rx);
	}
}
