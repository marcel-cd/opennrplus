// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the association with the FT it follows (TS 103 636-4
 * 5.8.3 - 5.8.6), sent by random access (pt_ra.c).
 *
 *  Request  Unicast header (FT's / own Long RD ID), MAC security 10 with
 *           One time HPC from the link's counter (S1), Association
 *           Request (setup cause initial, or re-association after an
 *           error; Power const as onrp_mac_power_constrained_set(); one
 *           flow), RD Capability (Release 2), Association Control (CB_M
 *           1, ULPeriod), Access Token = the latest Beacon Nonce (5.8.4).
 *           Its airtime is the FT's choice: the request only says
 *           what the node is (Power Const, FT Mode), the response gives
 *           the link (pt_resp.c).
 *  Release  ours in the next occurrence of the allocation, or
 *           over random access without one; released once the PHY sent
 *           it (5.8.6).
 * The answers: pt_resp.c; none: pt_noresp.c; listening and the timer:
 * pt_listen.c. The request of a move goes to another FT beside the
 * association, on a link counter of its own (pt_try.c).
 */

#include <errno.h>

#include <onrp/mac.h>
#include <onrp/mac/codes.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

void mac_pt_assoc_state(struct onrp_mac *mac, uint8_t st)
{
	if (mac->pt->as.state != st) {
		mac_log(mac, ONRP_MAC_LOG_DBG, "PT association: %s -> %s",
			onrp_mac_assoc_state_str(mac->pt->as.state), onrp_mac_assoc_state_str(st));
	}
	mac->pt->as.state = st;
}

/* The link's TX counter towards the FT (5.9.1.1: random start). */
static struct onrp_sec_tx_ctr *link_tx(struct onrp_mac *mac)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;

	if (mac->pt->look.trying) {
		return mac_pt_try_tx(mac);
	}
	if (!as->tx_ready || as->tx_peer != mac->pt->ft.long_id) {
		onrp_sec_tx_init(&as->tx, mac->env->random(mac->env->ctx),
				 (uint16_t)mac->env->random(mac->env->ctx));
		as->tx_ready = true;
		as->tx_peer = mac->pt->ft.long_id;
	}
	return &as->tx;
}

static int add(struct onrp_mac_pdu_builder *b, const struct onrp_mac_ie_val *v, int err)
{
	return err < 0 ? err : onrp_mac_pdu_add(b, v);
}

/* A router: FT Mode with its FT's beacons (6.4.2.4) —
 * the periods, its channel, and as Time to next the phase its frames
 * keep after the parent's (ft_follow.c; impl.: the request comes before
 * its first beacon, the phase is what it can promise). */
static void ft_mode_fill(const struct onrp_mac *mac, struct onrp_mac_assoc_req *r)
{
	const struct onrp_mac *ft = MAC_CELL(mac);

	if (ft == NULL || !ft->running || ft->ft->carrier == 0) {
		return;
	}
	r->ft_mode = true;
	r->nb_period = (uint8_t)onrp_mac_nb_period_code(ft->cfg.beacon.network_period_ms);
	r->cb_period = (uint8_t)onrp_mac_cb_period_code(ft->cfg.beacon.cluster_period_ms);
	r->next_cluster_channel = ft->ft->carrier;
	r->time_to_next_us = mac_ft_follow_ttn_us(ft); /* N1: drawn from its ID */
}

int mac_pt_assoc_request(struct onrp_mac *mac)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);
	uint32_t ft = mac_pt_ra_ft(mac)->long_id;
	bool sec = mac_sec_on(mac);
	struct onrp_mac_pdu_builder b;
	struct onrp_mac_ie_val v = {.type = ONRP_MAC_IE_ASSOC_REQ};
	uint8_t procs = (uint8_t)ONRP_CLAMP((int)c->harq_processes - 1, 0, 7);
	uint16_t sn;
	uint32_t hpc;

	if (onrp_sec_tx_next(link_tx(mac), &sn, &hpc) != 0) {
		return -EOVERFLOW; /* the counter at its end: the link ends (S1, sec.h) */
	}

	int err = mac_updu_begin(mac, &b, ra->pdu, sizeof(ra->pdu), ft, sn, hpc, sec);

	v.assoc_req.setup_cause = mac->pt->as.mode_change != MAC_MODE_NONE ? ONRP_MAC_SETUP_MODE_CHANGE
				  : mac->pt->look.trying  ? ONRP_MAC_SETUP_MOBILITY
				  : mac->pt->as.was_assoc ? ONRP_MAC_SETUP_REASSOC_ERROR
							 : ONRP_MAC_SETUP_INITIAL;
	v.assoc_req.power_const = mac->power_const;
	v.assoc_req.n_flows = 1;
	v.assoc_req.flow_ids[0] = ONRP_MAC_IE_UP_FLOW1;
	/* HARQ processes as count - 1 (impl., digest 9.4); MAX HARQ Re-TX
	 * 500 ms (code 30), revisit with data on the allocation. */
	v.assoc_req.harq_tx = (struct onrp_mac_harq_cfg){.processes = procs, .max_retx_delay = 30};
	v.assoc_req.harq_rx = v.assoc_req.harq_tx;
	ft_mode_fill(mac, &v.assoc_req);
	ra->req_ft_mode = v.assoc_req.ft_mode;
	ra->req_cell = v.assoc_req.ft_mode ? v.assoc_req.next_cluster_channel : 0U;
	err = add(&b, &v, err);
	mac_rd_cap_fill(mac, &v);
	err = add(&b, &v, err);
	v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ASSOC_CTRL};
	/* 5.8.4: a leaf asks not to monitor the Cluster Beacons (T2 keeps
	 * its time); a router keeps receiving them — they show at once that
	 * its parent's route changed (-4 6.4.3.2), which its cell passes on
	 * (rule L1), and it asks (pt_word.c). The FT's answer decides (none
	 * without an allocation). */
	v.assoc_ctrl.cb_m = !ra->req_ft_mode;
	v.assoc_ctrl.ul_period = mac->par.ul_period_code;
	err = add(&b, &v, err);
	/* 5.8.4: the Beacon Nonce; sent always (impl., doc/stack/mac.org). */
	v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ACCESS_TOKEN};
	v.access_token.nonce = ra->nonce;
	err = add(&b, &v, err);
	err = err < 0 ? err : mac_updu_end(mac, &b, ft, sn, hpc, sec);
	if (err < 0) {
		mac_log(mac, ONRP_MAC_LOG_ERR, "Association Request: build failed (%d)", err);
		return err;
	}
	ra->len = (uint16_t)err;
	ra->subslots = (uint8_t)onrp_phy_subslots_for(mac_sig_mcs(mac), ra->len);
	ra->mcs = mac_sig_mcs(mac);
	ra->req_hpc = hpc;
	ra->pdu_nonce = ra->nonce;
	return 0;
}

void mac_pt_assoc_release(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	mac_pt_try_stop(mac);
	mac_pt_ra_stop(mac);
	/* In the next occurrence of the allocation — no beacon, no
	 * RACH IE needed (5.8.6: "on a RACH or scheduled resource"). */
	if (mac->pt->as.state == ONRP_MAC_ASSOC_DONE &&
	    mac_pt_data_release(mac, ONRP_MAC_RELEASE_TERMINATION)) {
		mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_RELEASING);
		return;
	}

	int len = mac_release_build(mac, link_tx(mac), mac->pt->ft.long_id,
				    ONRP_MAC_RELEASE_TERMINATION, mac_sec_on(mac), ra->pdu,
				    sizeof(ra->pdu));

	if (len < 0) {
		return;
	}
	/* Random access needs a fresh RACH IE: beacons again. */
	mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_RELEASING);
	mac_pt_data_end(mac);
	ra->len = (uint16_t)len;
	ra->subslots = (uint8_t)onrp_phy_subslots_for(mac_sig_mcs(mac), ra->len);
	ra->mcs = mac_sig_mcs(mac);
	mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_RELEASING);
	mac_pt_ra_begin(mac, MAC_RA_RELEASE, now);
}

void mac_pt_assoc_start(struct onrp_mac *mac, uint64_t now)
{
	if (mac_pt_assoc_request(mac) != 0) {
		return;
	}
	if (!mac_pt_beside(mac)) {
		mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_RA);
	}
	mac_pt_ra_begin(mac, MAC_RA_REQUEST, now);
}

/* The association went (5.8.6: configuration, buffers, timers gone). */
void mac_pt_assoc_drop(struct onrp_mac *mac, uint8_t event, uint8_t cause, bool by_peer)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	bool was = as->state == ONRP_MAC_ASSOC_DONE || as->state == ONRP_MAC_ASSOC_RELEASING;
	struct onrp_mac_assoc_ind a = {
		.event = event,
		.peer_long_id = mac->pt->ft.long_id,
		.peer_short_id = mac->pt->ft.short_id,
		.cause = cause,
		.by_peer = by_peer,
	};

	mac_pt_try_stop(mac); /* what ran beside it */
	as->alloc.valid = false;
	/* A change of mode belongs to the association: the next one's request
	 * says what the node is (FT Mode or not, ft_mode_fill()). Kept, it
	 * left that request without the state that takes its answer — every
	 * answer dropped, for good (bench). */
	as->mode_change = MAC_MODE_NONE;
	as->mode_errs = 0;
	as->mode_at = 0;
	as->noresp = 0;
	as->mute_since = 0;
	mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_NONE);
	mac_pt_data_end(mac); /* operations, queue; beacons again if synced */
	if (was) {
		mac_assoc_indicate(mac, &a);
	}
}

/* A router's PT asks once its running FT has a channel (FT Mode);
 * one whose FT does not run (not appointed) asks as a PT, and so does one
 * whose FT waits for a frame to scan in (ft_scan.c): it has no cell, and
 * nothing of the FT's is on the radio meanwhile. */
bool mac_pt_assoc_wants(const struct onrp_mac *mac)
{
	const struct onrp_mac *ft = MAC_CELL(mac);

	return !mac->assoc_off && (!mac_sec_on(mac) || mac_keys_ready(mac)) &&
	       (ft == NULL || !ft->running || ft->ft->carrier != 0 || ft->ft->scan_wait);
}

static bool can_start(const struct onrp_mac *mac)
{
	return mac_pt_assoc_wants(mac) && mac->pt->ra.rach_ok && mac->pt->ra.has_nonce;
}

void mac_pt_assoc_synced(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;

	if (mac->state != ONRP_MAC_STATE_SYNCED) {
		return;
	}
	if (mac->assoc_off && as->state == ONRP_MAC_ASSOC_DONE) {
		mac_pt_assoc_release(mac, now);
		return;
	}
	/* E1: a fresh beacon in hand — the request that changes the mode. */
	if (as->state == ONRP_MAC_ASSOC_DONE && as->mode_change == MAC_MODE_WANT && can_start(mac)) {
		as->mode_change = MAC_MODE_SENT;
		mac_pt_assoc_start(mac, now);
		return;
	}
	if (as->state != ONRP_MAC_ASSOC_NONE || !can_start(mac)) {
		return;
	}
	/* 5.8.5: rejectTime holds for that FT, also across a new sync. */
	if (as->hold_ft == mac->pt->ft.long_id && as->hold_until > now) {
		mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_HOLD);
		return;
	}
	/* Random access needs LBT (5.3.1): the standby profile with LBT
	 * (doc/stack/mac.org, fixed choices). Nothing is scheduled here. */
	if (onrp_phy_profile(mac->env->phy) != ONRP_PHY_PROFILE_STANDBY_LBT) {
		int err = onrp_phy_profile_set(mac->env->phy, ONRP_PHY_PROFILE_STANDBY_LBT);

		if (err) {
			mac_log(mac, ONRP_MAC_LOG_WRN, "PT: profile standby+lbt refused (%d)", err);
		}
	}
	mac_pt_assoc_start(mac, now);
}

void mac_pt_assoc_lost(struct onrp_mac *mac)
{
	mac_pt_ra_stop(mac);
	if (mac->pt->as.state == ONRP_MAC_ASSOC_DONE) {
		mac->pt->as.was_assoc = true;
	}
	mac_pt_assoc_drop(mac, ONRP_MAC_ASSOC_LOST, 0, false);
}

void mac_pt_assoc_sent(struct onrp_mac *mac, uint8_t job)
{
	if (job == MAC_RA_REQUEST) {
		mac->pt->as.mute_since = 0;
		if (!mac_pt_beside(mac)) {
			mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_WAIT);
		}
		return;
	}
	/* 5.8.6: released once the PHY confirms the transmission. */
	mac->stats.releases++;
	mac_pt_assoc_drop(mac, ONRP_MAC_ASSOC_RELEASED, ONRP_MAC_RELEASE_TERMINATION, false);
}

void mac_pt_assoc_hold(struct onrp_mac *mac, uint16_t secs, uint64_t now)
{
	mac->pt->as.hold_until = now + ONRP_PHY_MS_TO_TICKS((uint64_t)secs * 1000U);
	mac->pt->as.hold_ft = mac->pt->ft.long_id;
	mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_HOLD);
}

void mac_pt_assoc_hold_over(struct onrp_mac *mac, uint64_t now)
{
	mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_NONE);
	if (mac->state == ONRP_MAC_STATE_SYNCED && can_start(mac)) {
		mac_pt_assoc_start(mac, now);
	}
}

