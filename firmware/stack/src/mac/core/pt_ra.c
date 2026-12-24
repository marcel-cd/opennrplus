// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: random access (TS 103 636-4 5.3) for the PDU in ra.pdu.
 *
 *  - Resource: the latest Cluster Beacon's Random Access Resource IE
 *    (5.3.3): the door, Repetition, SFN, MAX RACH Length, CW_MIN = 8 ×
 *    CWmin_sig, CW_MAX = 256 × CWmax_sig; valid for the smaller of two
 *    Cluster Beacon periods and its Validity (impl. reading of 5.3.3).
 *  - rachBackOff: uniform in [0, CW_CURRENT] door positions (5.3.3),
 *    from CW_MIN (not stated, digest 5.3); where exactly: pt_ra_plan.c.
 *  - Response window (5.3.4, 6.4.3.4): from subslot n + D + 1, one frame.
 *    Nothing in it: CW doubles up to CW_MAX, dectRachResourceFailure
 *    (10 s, 7.3) starts if not running, the PDU goes again (a request
 *    a bounded number of times, pt_noresp.c). A response resets CW and
 *    stops the timer; so does a RACH IE (5.3.3). Expired: RACH invalid,
 *    association released, FT selection again.
 *  - A router that tries another FT beside its association (pt_try.c):
 *    the same, towards that FT and on its grid (mac_pt_ra_ft()); what it
 *    knows of the door is the beacon it heard, its parent's are no news.
 *  - Data (pt_ra_data.c): the same, the feedback for the FT's DL TB
 *    in the header; its window and its answer go there.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

static uint16_t cw_min(const struct onrp_mac *mac)
{
	return (uint16_t)(8U * mac->pt->ra.rach.cw_min_sig);
}

static uint16_t cw_max(const struct onrp_mac *mac)
{
	return (uint16_t)(256U * mac->pt->ra.rach.cw_max_sig);
}

static void backoff_draw(struct onrp_mac *mac)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	ra->backoff = (uint16_t)(mac->env->random(mac->env->ctx) % (ra->cw + 1U));
	ra->need_plan = true;
	ra->wake = mac_now(mac);
}

void mac_pt_ra_beacon(struct onrp_mac *mac, const struct mac_beacon *b, uint32_t frame)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	if (mac->pt->look.trying) {
		return; /* its parent's: the door in hand is the other FT's */
	}
	if (b->has_token) {
		ra->has_nonce = true;
		ra->nonce = b->nonce;
	}
	if (b->has_cap && !mac_pt_sealed(mac)) { /* else its response's (S1) */
		ra->ft_delay = b->cap.harq_fb_delay;
	}
	if (b->kind != ONRP_MAC_BEACON_CLUSTER || !b->has_rach) {
		return;
	}
	ra->rach_ok = true;
	ra->rach = b->rach;
	ra->rach_frame = frame;
	ra->rach_sfn = b->cb.sfn;
	/* 5.3.3: a RACH IE stops dectRachResourceFailure — so the timer never
	 * ends requests that hear beacons but no answer (pt_noresp.c does). */
	ra->fail_running = false;
	if (ra->job != MAC_RA_NONE && ra->need_plan) {
		ra->wake = mac_now(mac);
	}
}

void mac_pt_ra_begin(struct onrp_mac *mac, uint8_t job, uint64_t now)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	(void)now;
	ra->job = job;
	if (!ra->cw_set) {
		ra->cw = cw_min(mac);
		ra->cw_set = true;
	}
	backoff_draw(mac);
}

static void cancel_ops(struct onrp_mac *mac)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	if (ra->on_air) {
		(void)onrp_phy_cancel(mac->env->phy, MAC_HANDLE(mac, MAC_H_PT_RA, ra->tx_seq));
		ra->tx_seq++; /* its OP_DONE is ignored */
	}
	if (ra->rx_open) {
		(void)onrp_phy_cancel(mac->env->phy, MAC_HANDLE(mac, MAC_H_PT_RESP, ra->rx_seq));
		ra->rx_seq++;
	}
	ra->on_air = false;
	ra->rx_open = false;
}

void mac_pt_ra_stop(struct onrp_mac *mac)
{
	cancel_ops(mac);
	mac->pt->ra.job = MAC_RA_NONE;
	mac->pt->ra.wake = 0;
	mac->pt->ra.need_plan = false;
}

void mac_pt_ra_answered(struct onrp_mac *mac)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	/* 5.3.4: no collision; CW_CURRENT = CW_MIN, timer stopped. The
	 * window ends with the answer (semi-continuous); its OP_DONE no
	 * longer counts. */
	ra->cw = cw_min(mac);
	ra->fail_running = false;
	ra->job = MAC_RA_NONE;
	ra->wake = 0;
	ra->rx_open = false;
	ra->rx_seq++;
}

/* Hand the planned transmission (and its response window) to the PHY. */
static void send(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;
	struct onrp_phy *phy = mac->env->phy;

	/* A newer beacon since the request was built: its Beacon Nonce
	 * (the FT accepts only its last few, 5.8.5). */
	if (ra->job == MAC_RA_REQUEST && ra->pdu_nonce != ra->nonce) {
		(void)mac_pt_assoc_request(mac);
	}

	struct onrp_mac_pt_data *d = &mac->pt->d;
	bool fb = ra->job == MAC_RA_DATA && d->fb_pending;
	const struct onrp_phy_tx tx = {
		.start_time = ra->tx_time,
		.handle = MAC_HANDLE(mac, MAC_H_PT_RA, ++ra->tx_seq),
		.carrier = ra->rach.channel ? ra->rach.channel_no : mac_pt_ra_carrier(mac, ra->tx_time),
		.receiver_id = mac_pt_ra_ft(mac)->short_id,
		.mcs = ra->mcs, /* a request: signalling; data: the link's */
		.tx_power = mac->par.tx_power_code,
		.lbt_period = MAC_STF_GI_TICKS, /* MINIMUM_LBT_PERIOD (7.2) */
		.lbt_threshold_dbm = mac_chan_thr_max(onrp_phy_caps(phy), mac_pt_ra_ft(mac)->carrier),
		.hdr = ONRP_PHY_HDR_T2_NO_HARQ, /* 5.8.4: answered by a MAC PDU */
		/* 5.5.1: feedback for the FT's DL TB "in the next packet". */
		.fb = fb ? (struct onrp_phy_fb){.format = ONRP_PHY_FB_FORMAT_1,
						.info = onrp_phy_fb1_info(d->fb_process, d->fb_ack, 0,
									  mac_la_cqi(&d->la))}
			 : (struct onrp_phy_fb){0},
		.data = ra->pdu,
		.len = ra->len,
	};
	int err;

	mac_pt_lis_before(mac, ra->tx_time - MAC_STF_GI_TICKS); /* the radio for this */
	mac_pt_win_before(mac, ra->tx_time - MAC_STF_GI_TICKS);
	err = onrp_phy_tx(phy, &tx);
	ra->wake = 0;
	if (err == 0 && fb) {
		d->fb_pending = false;
	}
	if (err == 0 && (ra->job == MAC_RA_REQUEST || ra->job == MAC_RA_DATA)) {
		const struct onrp_phy_rx rx = {
			.start_time = mac_pt_ra_window_open(mac, ra->tx_frame, ra->tx_time),
			.handle = MAC_HANDLE(mac, MAC_H_PT_RESP, ++ra->rx_seq),
			.duration = (uint32_t)mac_pt_ra_window_len(mac),
			.carrier = tx.carrier,
			.mode = ONRP_PHY_RX_SEMICONTINUOUS,
			.receiver_filter = onrp_phy_short_id(phy),
		};

		ra->on_air = true;
		err = onrp_phy_rx(phy, &rx);
		ra->rx_open = err == 0;
	} else {
		ra->on_air = err == 0;
	}
	if (err) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: random access refused (%d)", err);
		cancel_ops(mac);
		ra->cur_pos++;
		ra->need_plan = true;
		mac_pt_ra_plan(mac, now);
	}
}

void mac_pt_ra_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	if (ra->fail_running && mac_due(mac, ra->fail_at, now)) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: dectRachResourceFailure expired");
		ra->fail_running = false;
		ra->rach_ok = false;
		mac_pt_search(mac, now); /* 5.3.3: release, select an FT again */
		return;
	}
	if (ra->job == MAC_RA_NONE || ra->on_air || ra->rx_open) {
		return;
	}
	if (ra->need_plan && mac_due(mac, ra->wake, now)) {
		mac_pt_ra_plan(mac, now);
	}
	if (!ra->need_plan && mac_due(mac, ra->wake, now)) {
		send(mac, now);
	}
}

static void tx_done(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	ra->on_air = false;
	if (evt->result == ONRP_PHY_OK) {
		uint8_t job = ra->job;

		mac->stats.ra_tx++;
		if (job == MAC_RA_DATA) {
			struct onrp_mac_pt_data *d = &mac->pt->d;

			mac->stats.data.ra_tx++;
			mac->stats.data.keepalive += d->tb_ka && d->rv_ix == 0;
			if (d->rv_ix == 0) {
				mac->stats.data.tbs++;
			} else {
				mac->stats.data.retx++;
			}
			return; /* its window is open */
		}
		if (job == MAC_RA_RELEASE) {
			ra->job = MAC_RA_NONE;
		}
		mac_pt_assoc_sent(mac, job);
		return;
	}
	if (evt->result == ONRP_PHY_ERR_LBT_BUSY) {
		mac->stats.ra_busy++; /* 5.3.3: busy -> a new backoff */
	} else {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: random access TX %s",
			onrp_phy_result_str(evt->result));
	}
	cancel_ops(mac);
	ra->cur_pos++;
	backoff_draw(mac);
	mac_pt_ra_plan(mac, evt->time);
}

static void window_done(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	ra->rx_open = false;
	if (ra->job != MAC_RA_REQUEST && ra->job != MAC_RA_DATA) {
		return; /* answered */
	}
	/* 5.3.4: a collision. */
	mac->stats.ra_noresp++;
	if (ra->cw < cw_max(mac)) {
		ra->cw = (uint16_t)ONRP_MIN(ra->cw != 0 ? 2U * ra->cw : 1U, (uint32_t)cw_max(mac));
	}
	if (!ra->fail_running) {
		ra->fail_running = true;
		ra->fail_at = now + ONRP_PHY_MS_TO_TICKS(MAC_RACH_FAIL_MS);
	}
	ra->cur_pos++;
	if (ra->job == MAC_RA_DATA) {
		ra->job = MAC_RA_NONE;
		mac_pt_ra_data_noresp(mac, now);
		return;
	}
	mac_pt_assoc_noresp(mac, now);
}

void mac_pt_ra_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;
	uint32_t seq = MAC_H_SEQ(evt->handle);

	if (MAC_H_KIND(evt->handle) == MAC_H_PT_RA) {
		if (evt->type == ONRP_PHY_EVT_OP_DONE && seq == (ra->tx_seq & 0xFFFFFFU)) {
			tx_done(mac, evt);
		}
	} else if (seq == (ra->rx_seq & 0xFFFFFFU)) {
		if (evt->type == ONRP_PHY_EVT_RX && ra->job == MAC_RA_DATA) {
			mac_pt_ra_data_rx(mac, &evt->rx);
		} else if (evt->type == ONRP_PHY_EVT_RX && mac->pt->look.trying) {
			mac_pt_try_rx(mac, &evt->rx);
		} else if (evt->type == ONRP_PHY_EVT_RX) {
			mac_pt_assoc_on_rx(mac, &evt->rx, true);
		} else if (evt->type == ONRP_PHY_EVT_RX_ERR) {
			mac->stats.rx_err++;
		} else if (evt->type == ONRP_PHY_EVT_OP_DONE) {
			window_done(mac, evt->time);
		}
	} else if (evt->type == ONRP_PHY_EVT_RX) {
		mac_pt_assoc_on_rx(mac, &evt->rx, false); /* an older window's */
	}
	mac_pt_timer_arm(mac);
}
