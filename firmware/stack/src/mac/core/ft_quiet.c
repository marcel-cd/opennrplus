// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: whole frames without work of its own, for the scan's
 * measurements (TS 103 636-4 5.1.2 step 6; who asks: ft_scan_run.c,
 * ft_scan_listen.c).
 *
 * A frame is quiet when a measurement of all of it touches nothing the
 * cell or its PT does: no beacon in it or the next one, no door, no
 * last-minute scan in it or the one before, no child's occurrence, no PT
 * time of a router (T3). Before its cell begins (a router's first scan)
 * the frames hold only its PT's times, reserved or claimed.
 *
 * The search has an end. Everything that takes a frame comes round with
 * a period of the configuration (C2):
 *
 *   its Cluster and Network Beacons   beacon.cluster_period_ms,
 *                                     beacon.network_period_ms
 *   its door                          rach.every_frames, 255 at most
 *   a child's slot, its PT's          airtime.<profile>.repetition: the
 *                                     Resource Allocation's Repetition,
 *                                     255 frames at most (6.4.3.3)
 *   its parent's Cluster Beacons      the parent's period (a router)
 *
 * Within the longest of them each has shown every frame it takes. Where
 * none of those frames is quiet, a later one is quiet only by how the
 * periods fall against each other out there, and no measurement waits for
 * that: the search says "none", and the scan takes its way out
 * (mac_ft_scan_no_frame()). It costs that many steps only where no frame
 * is quiet; a cell with free frames finds one within a few. And where it
 * is a router's own slot that takes every frame, the answer comes from
 * the slot's period, after as many frames as its Repetition has
 * (mac_ft_resv_slot_all()).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

/* The longest Repetition a Resource Allocation carries (6.4.3.3: 8 bits),
 * and the most rach.every_frames holds. */
#define REPETITION_MAX 255U

uint32_t mac_ft_quiet_reach(const struct onrp_mac *mac)
{
	const struct onrp_mac_ft_resv *cb = &mac->ft->resv[1]; /* its parent's Cluster Beacons */
	uint32_t n = ONRP_MAX(mac->par.cluster_period_frames, mac->par.network_period_frames);

	n = ONRP_MAX(n, REPETITION_MAX);
	return cb->valid ? ONRP_MAX(n, cb->repeat) : n;
}

bool mac_ft_frame_quiet(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_ft_state *ft = mac->ft;

	/* Before its cell begins the frames hold only its PT's times. */
	if (mac->state != ONRP_MAC_STATE_BEACON) {
		return !mac_ft_resv_frame(mac, f);
	}
	/* Nor a child's occurrence in it, nor a whole-frame measurement in the
	 * frame before (the radio's gap; found with 30 nodes, a
	 * re-scan refused children's windows and met the last-minute scan). */
	return !(mac_ft_beacon_in(mac, f) || mac_ft_beacon_in(mac, f + 1U) ||
		 mac_ft_door_frame(mac, f) || f == ft->next_lms || f == ft->next_lms + 1U ||
		 (ft->lms_busy_op && f == ft->lms_frame + 1U) || mac_ft_data_in(mac, f) ||
		 mac_ft_resv_frame(mac, f));
}

bool mac_ft_quiet_frame(const struct onrp_mac *mac, uint64_t t, uint32_t *out)
{
	uint32_t f = mac_ft_frame_of(mac, t);

	if (mac_ft_frame_time(mac, f) < t) {
		f++;
	}
	/* A router whose PT's slot alone takes every frame (one in every
	 * frame, say): known from the slot's own period, without a step
	 * through the reach (ft_resv.c has the proof). */
	if (mac_ft_resv_slot_all(mac, f)) {
		return false;
	}
	for (uint32_t left = mac_ft_quiet_reach(mac); left > 0U; left--, f++) {
		if (mac_ft_frame_quiet(mac, f)) {
			*out = f;
			return true;
		}
	}
	return false;
}

uint16_t mac_ft_quiet_run(const struct onrp_mac *mac, uint32_t f, uint16_t most)
{
	uint16_t run = 1;

	while (run < most && mac_ft_frame_quiet(mac, f + run)) {
		run++;
	}
	return run;
}
