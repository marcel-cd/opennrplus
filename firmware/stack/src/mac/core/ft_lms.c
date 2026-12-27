// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the last-minute scan on the cluster channel (TS 103
 * 636-4 5.1.3; band 1: DECT_PROTECTED). RSSI-1 of all 48 subslots of
 * one frame, classified as in 5.1.2 step 3, gives the status of every
 * subslot of the FT's frame. Busy subslots, and all of them while no
 * valid status exists, are left out of the door the beacons announce
 * (5.3.2: "check one frame in advance … remove all subslots measured
 * busy") and of the allocations (5.1.2 step 8, 5.4.2).
 *
 * When (impl.): two frames before every Cluster Beacon, so the result is
 * in before the beacon is built, and at least every 800 ms (dectProTime
 * for scheduled resources, 7.3); the status counts as valid for twice
 * that. Subslots the FT's children use in the measured frame keep their
 * status (5.1.2 step 6: own use need not be re-measured).
 *
 * A router whose PT listens in its parent's broadcast window
 * (T3) measures the longest run of the frame outside that window and its
 * radio's gap; the window's subslots keep their status (impl.: as its
 * own use). Its door the same: received and announced outside it.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define LMS_VALID_TICKS (2U * MAC_LMS_MAX_FRAMES * (uint64_t)ONRP_PHY_FRAME_TICKS)

/* The run a measurement takes: the whole frame, or outside the window. */
static void lms_run(const struct onrp_mac *mac, uint8_t *a, uint8_t *n)
{
	mac_ft_resv_run(mac_ft_resv_win_keep(mac), 0U, ONRP_PHY_SUBSLOTS_PER_FRAME, a, n);
}

uint64_t mac_ft_lms_mask(const struct onrp_mac *mac)
{
	uint8_t a, n;

	lms_run(mac, &a, &n);
	return n >= 64U ? ~0ULL : ((1ULL << n) - 1U) << a;
}

void mac_ft_lms_measure(struct onrp_mac *mac, uint64_t start, uint32_t frame)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	uint8_t a, n;

	lms_run(mac, &a, &n);

	const struct onrp_phy_rssi r = {
		.start_time = start + (uint64_t)a * ONRP_PHY_SUBSLOT_TICKS,
		.handle = MAC_HANDLE(mac, MAC_H_FT_LMS, ++ft->lms_seq),
		/* For the frames it is valid in: two on, the next channel's
		 * before the cell changes (rule F1). */
		.carrier = frame == UINT32_MAX ? ft->carrier : mac_ft_carrier(mac, frame + 2U),
		.subslots = n,
		.interval = ONRP_PHY_RSSI_FRAME,
	};
	int err = n != 0U ? onrp_phy_rssi(mac->env->phy, &r) : -ENOSPC;

	if (err) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "last-minute scan of frame %u refused (%d)",
			(unsigned int)frame, err);
		return;
	}
	ft->lms_frame = frame;
	ft->lms_off = a;
	ft->lms_busy_op = true;
}

/* Subslots of frame f in use by children (their status is kept). */
static uint64_t own_use(const struct onrp_mac *mac, uint32_t f)
{
	uint64_t m = 0;

	if (f == UINT32_MAX) {
		return 0;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (c->used && mac_alloc_in(&c->alloc, f)) {
			m |= mac_alloc_mask(&mac->ft->fm, &c->alloc);
		}
	}
	return m | mac_ft_xfer_mask(mac, f); /* transfer slots: a child may send there */
}

static void classify(struct onrp_mac *mac, const struct onrp_phy_rssi_info *r)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	int8_t thr = mac_chan_thr_max(onrp_phy_caps(mac->env->phy), ft->carrier);
	uint64_t keep = own_use(mac, ft->lms_frame);
	uint64_t busy = ft->fm.busy, possible = ft->lms_possible;

	if (!ft->fm.busy_valid) {
		busy = ~0ULL; /* unmeasured subslots have no valid status */
		possible = 0;
	}
	for (int i = 0; i < r->n && i + ft->lms_off < (int)ONRP_PHY_SUBSLOTS_PER_FRAME; i++) {
		uint64_t bit = 1ULL << (i + ft->lms_off);
		int8_t x = r->subslot[i];

		if (keep & bit) {
			continue;
		}
		busy &= ~bit;
		possible &= ~bit;
		/* As the channel scan (chan.c): unmeasured or saturated is
		 * busy (impl.); free <= RSSI_THRESHOLD_MIN, possible <=
		 * RSSI_THRESHOLD_MAX (5.1.2 step 3, 7.2). */
		if (x == ONRP_PHY_RSSI_NOT_MEASURED || x > 0 || x > thr) {
			busy |= bit;
		} else if (x > MAC_RSSI_THRESHOLD_MIN_DBM) {
			possible |= bit;
		}
	}
	/* A frame has 48 subslots: the bits above stay "busy" so a mask
	 * never accepts them. */
	busy |= ~((1ULL << ONRP_PHY_SUBSLOTS_PER_FRAME) - 1U);
	if (busy != ft->fm.busy && ft->fm.busy_valid) {
		mac_log(mac, ONRP_MAC_LOG_INF, "last-minute scan: busy subslots now 0x%08x%04x",
			(unsigned int)((busy >> 16) & 0xFFFFFFFFU), (unsigned int)(busy & 0xFFFFU));
	}
	ft->fm.busy = busy;
	ft->lms_possible = possible;
	ft->fm.busy_valid = true;
}

void mac_ft_lms_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_ft_state *ft = mac->ft;

	if (MAC_H_SEQ(evt->handle) != (ft->lms_seq & 0xFFFFFFU)) {
		return;
	}
	if (evt->type == ONRP_PHY_EVT_RSSI) {
		classify(mac, &evt->rssi);
		ft->lms_at = evt->time;
		return;
	}
	if (evt->type == ONRP_PHY_EVT_OP_DONE) {
		ft->lms_busy_op = false;
		if (evt->result != ONRP_PHY_OK) {
			mac_log(mac, ONRP_MAC_LOG_WRN, "last-minute scan: %s",
				onrp_phy_result_str(evt->result));
		}
	}
}

/* Frame f can be measured whole: no beacon in it or the next one (the
 * radio needs its gap), no door, no PT time of a router (T3); strict:
 * nor a child's occurrence (its UL would be lost). */
bool mac_ft_lms_frame(const struct onrp_mac *mac, uint32_t f, bool strict)
{
	uint8_t a, n;

	lms_run(mac, &a, &n);
	return !mac_ft_beacon_in(mac, f) && !mac_ft_beacon_in(mac, f + 1U) &&
	       !mac_ft_door_frame(mac, f) && !mac_ft_resv_part(mac, f, a, n) &&
	       (!strict || !mac_ft_data_in(mac, f));
}

uint32_t mac_ft_lms_next(const struct onrp_mac *mac, uint32_t after)
{
	uint32_t period = mac->par.cluster_period_frames;
	uint32_t cb = mac->ft->next_cb;
	uint32_t f;

	/* Two before the next Cluster Beacon still ahead — not one the last
	 * measurement (after - 1) served already, being in its reach — but
	 * not later than MAC_LMS_MAX_FRAMES from now; if that frame is taken,
	 * an earlier one: the result must be in before the beacon is built,
	 * and a whole frame measured just before a beacon leaves the radio no
	 * gap for it (found with 30 nodes). */
	while (cb < after + 2U || (after - 1U < cb && cb - (after - 1U) <= 2U + MAC_LMS_SEARCH)) {
		cb += period;
	}
	f = ONRP_MIN(cb - 2U, after + MAC_LMS_MAX_FRAMES);
	/* Without a quiet frame, one where a child's UL is lost at worst. */
	for (int strict = 1; strict >= 0; strict--) {
		for (uint32_t i = 0; i < MAC_LMS_SEARCH && f - i >= after; i++) {
			if (mac_ft_lms_frame(mac, f - i, strict != 0)) {
				return f - i;
			}
			if (f - i == after) {
				break;
			}
		}
	}
	return f; /* none in reach: the caller skips it (mac_ft_lms_frame()) */
}

void mac_ft_lms_recheck(struct onrp_mac *mac)
{
	/* Rule T3: a slot given after the next measurement was planned (a
	 * router child's new one met it, simulator) moves the
	 * measurement, not the slot. */
	if (!mac_ft_lms_frame(mac, mac->ft->next_lms, true)) {
		mac->ft->next_lms = mac_ft_lms_next(mac, mac_ft_frame_of(mac, mac_now(mac)) + 1U);
	}
}

static bool lms_valid(const struct onrp_mac *mac)
{
	return mac->ft->fm.busy_valid && mac_now(mac) <= mac->ft->lms_at + LMS_VALID_TICKS;
}

bool mac_ft_lms_free(const struct onrp_mac *mac, uint64_t mask)
{
	return lms_valid(mac) && (mac->ft->fm.busy & mask) == 0;
}

void mac_ft_door_announce(struct onrp_mac *mac, uint8_t *start, uint8_t *len)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	uint8_t best = 0, best_at = fm->door_start, run = 0;
	uint64_t keep = mac_ft_resv_win_keep(mac); /* a router: its parent's window */

	/* The counter is wider than the two it is compared with: an 8-bit one
	 * could never pass a sum above 255. */
	for (unsigned int s = fm->door_start; s < (unsigned int)fm->door_start + fm->door_len; s++) {
		bool ok = mac_ft_lms_free(mac, 1ULL << s) && (keep >> s & 1U) == 0U;

		run = ok ? (uint8_t)(run + 1U) : 0U;
		if (run > best) {
			best = run;
			best_at = (uint8_t)(s + 1U - run);
		}
	}
	if (best == 0 && *len != 0) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "door: subslots %u-%u all busy, none announced",
			fm->door_start, fm->door_start + fm->door_len - 1U);
	} else if (best != 0 && (best != *len || best_at != *start)) {
		mac_log(mac, ONRP_MAC_LOG_INF, "door: subslots %u-%u announced (%u of %u free)",
			best_at, best_at + best - 1U, best, fm->door_len);
	}
	*start = best_at;
	*len = best;
}
