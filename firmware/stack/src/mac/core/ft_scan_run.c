// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the scan's measurement (TS 103 636-4 5.1.2 steps 2, 3;
 * the choice: ft_scan.c). A channel's frames go to the radio as RSSI-1
 * measurements, a report per frame, each subslot kept at its highest
 * value.
 *
 *  - Without a grid (a gateway's first scan): the channel's frames back
 *    to back, the channels one after the other.
 *  - On a grid — a re-scan on its cell's, a router's first scan on its
 *    parent's (mac_ft_follow_prepare()) — only whole frames without an
 *    operation of its own or of its PT (5.1.2 step 6), in runs. A router's
 *    first scan in runs of at most MAC_SCAN_RUN_MAX frames (rule
 *    T3): its PT keeps its slot and the parent's Cluster Beacon window
 *    (reservations) and claims what else it needs — a random access and
 *    its answer window (mac_ft_scan_first(), pt_claim.c) — the next run
 *    keeps off it. Missing a few frames of the period is fine; missing
 *    its parent's beacons for 20 s was not (bench: a PT without a slot,
 *    its windows and random access refused for the whole scan).
 *  - A first scan, a router's or a gateway's, listens on the network's
 *    beacon channel first, then a frame per channel (ft_scan_listen.c).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"


uint16_t mac_ft_scan_frames(const struct onrp_mac *mac)
{
	return mac->ft->follow != NULL && !mac->ft->rescan && mac->cfg.beacon.network_channel == 0U
		       ? (uint16_t)ONRP_MIN(mac->par.cluster_period_frames, UINT16_MAX)
		       : 1U;
}

bool mac_ft_scan_first(const struct onrp_mac *mac)
{
	const struct onrp_mac_ft_state *ft = mac->ft;

	/* On its parent's grid: the parent's Cluster Beacon window is
	 * reserved (mac_ft_follow_prepare(), the PT was associated). */
	return mac->running && mac->state == ONRP_MAC_STATE_SCAN && !ft->scanned &&
	       ft->follow != NULL && ft->resv[1].valid;
}

void mac_ft_scan_next(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;

	uint64_t later = 0; /* a refused start: this much later (frames' ticks) */

	if (mac_ft_scan_listen_next(mac, now)) {
		return; /* a first scan: the beacon channel first */
	}
	while (ft->scan_ix < ft->n_chan) {
		uint64_t t = mac_earliest(mac, now, ONRP_PHY_OP_RSSI) + later;
		uint16_t run = 1;

		if (ft->scan_left == 0) {
			ft->scan_left = mac_ft_scan_frames(mac);
			memset(ft->scan_max, ONRP_PHY_RSSI_NOT_MEASURED, sizeof(ft->scan_max));
		}
		/* On a grid: whole frames without an operation of its own or
		 * its PT's, as many in a row as it still needs — a router's
		 * first scan MAC_SCAN_RUN_MAX at most (T3). */
		if (ft->rescan || ft->resv[1].valid) {
			uint16_t most = ft->scan_left;
			uint32_t f;

			if (!mac_ft_quiet_frame(mac, t, &f)) {
				mac_ft_scan_no_frame(mac, now); /* none in reach: not now */
				return;
			}
			if (!ft->rescan) {
				most = (uint16_t)ONRP_MIN(most, MAC_SCAN_RUN_MAX);
			}
			ft->scan_frame = f;
			t = mac_ft_frame_time(mac, f);
			run = mac_ft_quiet_run(mac, f, most);
		} else {
			run = ft->scan_left;
		}

		const struct onrp_phy_rssi r = {
			.start_time = t,
			.handle = MAC_HANDLE(mac, MAC_H_FT_SCAN, ++ft->scan_seq),
			.carrier = ft->chan[ft->scan_ix].carrier,
			/* SCAN_MEAS_DURATION = 24 slots (7.2) a frame, a report each. */
			.subslots = (uint32_t)run * ONRP_PHY_SUBSLOTS_PER_FRAME,
			.interval = ONRP_PHY_RSSI_FRAME,
		};
		int err = onrp_phy_rssi(mac->env->phy, &r);

		if (err == 0) {
			ft->scan_run = run;
			return;
		}
		/* A router's PT holds the radio there (its random access):
		 * the measurement waits for it, a frame at a time, rather
		 * than the channel going unmeasured. */
		if (err == -EBUSY && later < MAC_SCAN_WAIT_FRAMES * ONRP_PHY_FRAME_TICKS) {
			later += ONRP_PHY_FRAME_TICKS;
			continue;
		}
		mac_log(mac, ONRP_MAC_LOG_WRN, "scan: channel %u refused (%d), skipped", r.carrier,
			err);
		ft->scan_left = 0;
		ft->scan_ix++;
		later = 0;
	}
	mac_ft_scan_finish(mac, now);
}

/* A report: each subslot's highest RSSI-1 so far (5.1.2 step 3; a
 * saturated one, > 0, stays the highest). */
static void scan_take(struct onrp_mac_ft_state *ft, const struct onrp_phy_rssi_info *ri)
{
	for (uint8_t i = 0; i < ri->n && i < ONRP_PHY_SUBSLOTS_PER_FRAME; i++) {
		int8_t x = ri->subslot[i], *m = &ft->scan_max[i];

		if (x != ONRP_PHY_RSSI_NOT_MEASURED &&
		    (*m == ONRP_PHY_RSSI_NOT_MEASURED || x > *m)) {
			*m = x;
		}
	}
}

void mac_ft_scan_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_ft_state *ft = mac->ft;

	if (MAC_H_SEQ(evt->handle) != (ft->scan_seq & 0xFFFFFFU) || ft->scan_ix >= ft->n_chan) {
		return;
	}

	struct onrp_mac_chan *ch = &ft->chan[ft->scan_ix];

	if (mac_ft_scan_listen_evt(mac, evt)) {
		return;
	}
	if (evt->type == ONRP_PHY_EVT_RSSI) {
		scan_take(ft, &evt->rssi);
		return;
	}
	if (evt->type != ONRP_PHY_EVT_OP_DONE) {
		return;
	}
	if (evt->result == ONRP_PHY_OK && ft->scan_left > ft->scan_run) {
		ft->scan_left -= ft->scan_run; /* the channel's next frames */
		ft->scan_retry = 0;
		mac_ft_scan_next(mac, evt->time);
		return;
	}
	if (evt->result == ONRP_PHY_OK) {
		mac_chan_classify(ch, ft->scan_max, ONRP_PHY_SUBSLOTS_PER_FRAME,
				  mac_chan_thr_max(onrp_phy_caps(mac->env->phy), ch->carrier));
		ch->done = true;
	} else if ((evt->result == ONRP_PHY_ERR_LATE || evt->result == ONRP_PHY_ERR_CONFLICT) &&
		   ft->scan_retry < MAC_SCAN_RETRIES) {
		ft->scan_retry++; /* the same frames again, from the next free ones */
		mac_ft_scan_next(mac, evt->time);
		return;
	} else {
		mac_log(mac, ONRP_MAC_LOG_WRN, "scan: channel %u %s, skipped", ch->carrier,
			onrp_phy_result_str(evt->result));
	}
	ft->scan_retry = 0;
	ft->scan_left = 0;
	ft->scan_ix++;
	mac_ft_scan_next(mac, evt->time);
}
