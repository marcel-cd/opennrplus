// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: what the FT sends it (TS 103 636-4 5.8.5, 5.8.6).
 *
 *  Response accepted: its Access Token must be the request's HPC
 *           (Association Nonce), else discarded and FT selection again;
 *           the Resource Allocation (DL + UL, every Repetition frames
 *           from the next frame with the SFN value) is taken; one it
 *           cannot use is released. Its link (airtime.c): with the
 *           OpenNR+ airtime IE, how often it listens and whether always;
 *           no allocation with that IE: random access only. Rejected (the Access Token checked
 *           alike, impl.): no new request to that FT for rejectTime;
 *           "Short RD ID conflict" first picks a new Short RD ID
 *           (4.2.3.3). A pledge refused as "non-secured" (joining
 *           closed, or no room for a pledge) searches again for an FT
 *           that announces joining (J1). Refused for lack of room
 *           (no HW or radio capacity): it searches for another parent
 *           (impl.; pt_select.c passes that FT over meanwhile).
 *  Release  in a DL listen occurrence: only newer than the response on
 *           the FT's link counter (replay, S1); released, then a pause
 *           of assoc.reject_time_s before associating again (impl.);
 *           released for lack of resources: another parent, as refused.
 *  Dropped  a response after its window, while it waits for none, or
 *           from another FT: counted, each by its why.
 */

#include <errno.h>

#include <onrp/mac.h>
#include <onrp/mac/codes.h>

#include "data_priv.h"

/* 4.2.3.3: a new random Short RD ID (the FT knew ours with another
 * Long RD ID). */
static void short_id_renew(struct onrp_mac *mac)
{
	uint16_t old = onrp_phy_short_id(mac->env->phy), id;

	do {
		id = (uint16_t)mac->env->random(mac->env->ctx);
	} while (id == 0x0000U || id == ONRP_PHY_SHORT_ID_BROADCAST || id == old);
	(void)onrp_phy_short_id_set(mac->env->phy, id);
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: Short RD ID 0x%04x in use, now 0x%04x", old, id);
}

static void rejected(struct onrp_mac *mac, const struct onrp_mac_assoc_resp *r, uint64_t now)
{
	int32_t secs = 0;

	(void)onrp_mac_code_value(ONRP_MAC_CODE_REJECT_TIMER_S, r->reject_timer, &secs);

	const struct onrp_mac_assoc_ind a = {
		.event = ONRP_MAC_ASSOC_REJECTED,
		.peer_long_id = mac->pt->ft.long_id,
		.peer_short_id = mac->pt->ft.short_id,
		.cause = r->reject_cause,
		.reject_time_s = (uint16_t)secs,
	};

	mac->stats.assoc_rej++;
	if (r->reject_cause == ONRP_MAC_REJECT_SHORT_ID_CONFLICT) {
		short_id_renew(mac);
	}
	/* 5.8.5: no new request to that FT until rejectTime is over. */
	mac_pt_assoc_hold(mac, (uint16_t)secs, now);
	mac_assoc_indicate(mac, &a);
	if ((mac->pledge && r->reject_cause == ONRP_MAC_REJECT_NON_SECURED) ||
	    r->reject_cause == ONRP_MAC_REJECT_NO_HW_CAPACITY ||
	    r->reject_cause == ONRP_MAC_REJECT_NO_RADIO_CAPACITY) {
		mac->pt->parent_id = 0; /* it does not count the node any more */
		if (r->reject_cause == ONRP_MAC_REJECT_NO_HW_CAPACITY ||
		    r->reject_cause == ONRP_MAC_REJECT_NO_RADIO_CAPACITY) {
			mac_pt_no_room(mac, now);
		}
		mac_pt_search(mac, now);
	}
}

struct onrp_mac_pt_answer mac_pt_answer(const struct mac_updu *u, const struct onrp_phy_rx_info *rx)
{
	return (struct onrp_mac_pt_answer){
		.stf = rx->stf_time, .rssi_2 = rx->rssi_2, .snr = rx->snr,
		.short_id = rx->plcf.transmitter_id, .sn = u->hdr.sn, .hpc = u->hpc,
		.secured = u->secured, .has_cap = u->has_cap,
		.harq_delay = u->cap.phy.harq_fb_delay,
		.has_alloc = u->has_alloc, .has_ctrl = u->has_ctrl, .has_airtime = u->has_airtime,
		.alloc = u->alloc, .ctrl = u->ctrl, .airtime = u->airtime,
	};
}

/* An accepted response: its allocation (6.4.3.3). */
void mac_pt_assoc_accepted(struct onrp_mac *mac, const struct onrp_mac_pt_answer *u, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	const struct onrp_mac_res_alloc *r = &u->alloc;
	const struct onrp_airtime_link *k = &mac->pt->lk;
	uint32_t f = mac_pt_frame_of(mac, u->stf);

	if (u->secured) {
		/* Its parent's, whatever a beacon said (S1, pt_word.c). */
		mac->pt->ft.short_id = u->short_id;
		mac->pt->ra.ft_delay = u->has_cap ? u->harq_delay : mac->pt->ra.ft_delay;
	}
	mac_pt_link_take(mac, u);
	if (!u->has_alloc && u->has_airtime) {
		/* No allocation: random access only. */
		as->len = k->length;
		as->alloc = (struct onrp_mac_alloc){.part = as->len};
		as->dl_start = as->ul_start = 0;
		as->first_sfn = 0;
	} else if (!u->has_alloc || !mac_pt_alloc_take(mac, r, f)) {
		/* 5.8.5: a configuration it cannot work with: release. */
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: association without a usable allocation");
		as->state = ONRP_MAC_ASSOC_DONE;
		mac_pt_assoc_release(mac, now);
		return;
	}
	as->rx_hpc = u->hpc;
	as->rx_sn = u->sn;
	as->was_assoc = true;
	as->ft_mode = mac->pt->ra.req_ft_mode;
	as->told_cell = mac->pt->ra.req_cell;
	mac->pt->sr_new = true; /* every association registers (mesh_sr.c) */
	/* 6.4.3.18: the FT's CB_M; a router keeps its parent's beacons. */
	as->cb_skip = u->has_ctrl && u->ctrl.cb_m;
	mac->pt->d.t2_only = mac->pt->d.t2_only && as->cb_skip;
	if (as->mode_change != MAC_MODE_NONE) {
		/* E1, a change of operating mode: the new slot; link, HARQ and
		 * queue go on (the FT began anew and asks for the link HPC
		 * again, ft_assoc.c). */
		as->mode_change = MAC_MODE_NONE;
		as->mode_errs = 0;
		mac_log(mac, ONRP_MAC_LOG_INF, "PT: 0x%08x took the change: %s, a slot every %u frames",
			(unsigned int)mac->pt->ft.long_id, as->ft_mode ? "a router" : "PT only",
			as->alloc.repeat);
		mac_pt_data_realloc(mac, now);
		return;
	}
	mac->pt->link_q = (uint16_t)(8U * mac_link_estimate(mac, &mac->pt->ft)); /* A1 */
	mac_pt_trust_took(mac);
	mac->pt->parent_carrier = mac->pt->ft.carrier; /* searched early after a loss */
	mac->pt->parent_id = mac->pt->ft.long_id;
	mac->pt->full_id = 0;
	mac->pt->wait_until = 0;
	mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_DONE);
	if (MAC_CELL(mac) != NULL && MAC_CELL(mac)->state == ONRP_MAC_STATE_BEACON) {
		/* Rule T3 b, c: its cell runs — planned around the new slot
		 * before the slot's first occurrence. */
		(void)mac_ft_follow_replan(MAC_CELL(mac), now);
	}
	mac->stats.assoc_ok++;
	mac_pt_route_again(mac); /* E1: the node its cell routed for */

	/* Data on the allocation, T2; the FT's ULPeriod is binding.
	 * Before the indication: what the upper layer queues in it stays
	 * (a router's data service sends what it kept). */
	int32_t ul_s = 0;

	if (u->has_ctrl) {
		(void)onrp_mac_code_value(ONRP_MAC_CODE_UL_PERIOD_S, u->ctrl.ul_period, &ul_s);
	}
	mac_pt_data_begin(mac, now, u->hpc, u->sn, (uint16_t)ul_s);
	/* A new link: its data from the signalling MCS up, with what its
	 * response showed of the FT's signal here (la.c). */
	mac_la_reset(&mac->pt->d.la, mac_sig_mcs(mac));
	mac_la_heard(&mac->pt->d.la, u->snr);

	struct onrp_mac_assoc_ind a = {
		.event = ONRP_MAC_ASSOC_ACCEPTED,
		.peer_long_id = mac->pt->ft.long_id,
		.peer_short_id = u->short_id,
		.power_const = mac->power_const,
		.link = *k,
		.rssi_2 = u->rssi_2,
	};

	mac_pt_alloc_info(mac, &a.alloc);
	mac_assoc_indicate(mac, &a);
	mac_pt_sr_tick(mac, now); /* its registration */
}

/* The FT's link counter only goes up (S1): an older PDU is a replay. */
static bool newer(const struct onrp_mac_pt_assoc *as, const struct mac_updu *u)
{
	return (((uint64_t)u->hpc << 12) | u->hdr.sn) > (((uint64_t)as->rx_hpc << 12) | as->rx_sn);
}

void mac_pt_assoc_on_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx, bool in_window)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	uint64_t now = mac_now(mac);
	struct mac_updu u;
	int err = mac_updu_open(mac, rx->data, rx->len, &u);

	if (!in_window) {
		/* An older window's (answered, given up): an answer there is
		 * counted, nothing taken. */
		mac->stats.resp_late += err == 0 && u.has_resp;
		return;
	}
	if (err == -EBADMSG || err == -EACCES) {
		mac->stats.sec_err++;
		return;
	}
	if (err == 0 && u.has_resp && u.hdr.tx_addr != mac->pt->ft.long_id) {
		mac->stats.resp_sender++; /* dropped: another FT's */
		return;
	}
	if (err || u.hdr.tx_addr != mac->pt->ft.long_id) {
		mac->stats.rx_bad++;
		return;
	}
	mac->stats.rx++;

	bool waits = as->state == ONRP_MAC_ASSOC_WAIT ||
		     (as->state == ONRP_MAC_ASSOC_DONE && as->mode_change == MAC_MODE_SENT);

	/* An answer not taken is counted by why — a streak of "no
	 * response" with the parent accepting every request was invisible. */
	if (u.has_resp && !waits) {
		mac->stats.resp_state++;
		mac_log(mac, ONRP_MAC_LOG_DBG, "PT: an Association Response while %s: dropped",
			onrp_mac_assoc_state_str(as->state));
	} else if (u.has_resp) {
		/* 5.8.5: our Association Nonce, or it is not our answer. The
		 * standard then selects an FT again; here the request stays
		 * unanswered and goes again (impl., pt_noresp.c): anyone can
		 * send an old answer, it must not cost the node its parent. */
		if (u.secured && (!u.has_token || u.token != mac->pt->ra.req_hpc)) {
			mac->stats.sec_err++;
			mac_log(mac, ONRP_MAC_LOG_WRN, "PT: Association Nonce wrong: dropped");
			return;
		}
		mac_pt_ra_answered(mac);
		as->noresp = 0;
		if (u.resp.accepted) {
			const struct onrp_mac_pt_answer a = mac_pt_answer(&u, rx);

			mac_pt_assoc_accepted(mac, &a, now);
		} else if (as->mode_change != MAC_MODE_NONE) {
			mac_pt_mode_rejected(mac, u.resp.reject_cause, now); /* as it was */
		} else {
			rejected(mac, &u.resp, now);
		}
		return;
	}
	if (u.has_rel && as->state == ONRP_MAC_ASSOC_DONE) {
		if (u.secured && !newer(as, &u)) {
			mac->stats.replay++;
			return;
		}
		mac_pt_assoc_released(mac, u.rel.cause, now);
	}
}

void mac_pt_assoc_released(struct onrp_mac *mac, uint8_t cause, uint64_t now)
{
	mac->stats.releases++;
	mac_pt_assoc_drop(mac, ONRP_MAC_ASSOC_RELEASED, cause, true);
	mac_pt_assoc_hold(mac, mac->cfg.assoc.reject_time_s, now);
	if (cause == ONRP_MAC_RELEASE_NO_HW_RESOURCES ||
	    cause == ONRP_MAC_RELEASE_NO_RADIO_RESOURCES) {
		mac_pt_no_room(mac, now);
		mac_pt_search(mac, now); /* its parent is full: another one */
	}
}

