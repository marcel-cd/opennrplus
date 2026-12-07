// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the background scan (TS 103 636-4 5.1.2). Each
 * candidate channel (chan.c) is measured for SCAN_MEAS_DURATION, one
 * frame (7.2) — a router's first scan for one Cluster Beacon period
 * (impl., decided by the user 2026-12-04: a frame does not see the
 * beacons of cells nearby, which come once in 1-2 s; two cells of other
 * branches on one channel had cut off the end of a hall, simulator
 * 4.5c). Each subslot by its highest RSSI-1 over the measurement (step
 * 3), classified as free / possible / busy. The first scan runs before
 * the FT has a grid, the channels back to back; a re-scan
 * (scanStatusValid expired) and a router's scan put the measurement into
 * frames without own operations, in runs, so the subslots the FT (and
 * its PT) use are not measured (5.1.2 step 6). No early stop (step 4 is
 * a "may"). The result starts the beaconing (ft.c) or, after a re-scan,
 * only renews scanStatusValid.
 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"


void mac_ft_channel_indicate(struct onrp_mac *mac, const struct onrp_mac_chan *ch)
{
	struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_CHANNEL,
		.channel = {.carrier = mac->ft.carrier, .scanned = mac->ft.scanned},
	};

	if (ch != NULL) {
		ind.channel.channels = mac->ft.n_chan;
		ind.channel.free = ch->free;
		ind.channel.possible = ch->possible;
		ind.channel.busy = ch->busy;
	}
	mac_indicate(mac, &ind);
}

/* The scan's measurement of a carrier, or NULL. */
static const struct onrp_mac_chan *measured(const struct onrp_mac_ft_state *ft, uint16_t carrier)
{
	for (int i = 0; i < ft->n_chan; i++) {
		if (ft->chan[i].done && ft->chan[i].carrier == carrier) {
			return &ft->chan[i];
		}
	}
	return NULL;
}

/* The scan's choice among the channels the cell is not on, or NULL. */
static const struct onrp_mac_chan *best_other(const struct onrp_mac_ft_state *ft)
{
	struct onrp_mac_chan tmp[ONRP_MAC_CHAN_MAX];
	int n = 0, k;

	for (int i = 0; i < ft->n_chan; i++) {
		if (ft->chan[i].carrier != ft->carrier) {
			tmp[n++] = ft->chan[i];
		}
	}
	k = mac_chan_select(tmp, n);
	return k >= 0 ? measured(ft, tmp[k].carrier) : NULL;
}

void mac_ft_scan_done(struct onrp_mac *mac, int ix, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	const struct onrp_mac_chan *ch = ix >= 0 ? &ft->chan[ix] : NULL;

	/* 5.1.2 step 6: the result is valid for scanStatusValid. */
	ft->scan_valid_until = now + ONRP_PHY_MS_TO_TICKS(MAC_SCAN_STATUS_VALID_MS);
	if (ft->rescan) {
		ft->rescan = false;
		/* Loaded, or asked for: the cell changes to the best other
		 * channel (rule F1, ft_chmove.c). */
		mac_ft_chmove_scanned(mac, best_other(ft), measured(ft, ft->carrier));
		return;
	}
	ft->scanned = true;
	ft->carrier = ch != NULL ? ch->carrier : onrp_phy_carrier(mac->env->phy);
	if (ch == NULL) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "scan measured nothing: channel %u", ft->carrier);
	}
	mac_ft_channel_indicate(mac, ch);
	mac_ft_begin(mac, now);
}

static void scan_finish(struct onrp_mac *mac, uint64_t now)
{
	const struct onrp_mac_ft_state *ft = &mac->ft;
	int ix = mac_chan_select(ft->chan, ft->n_chan);

	for (int i = 0; i < ft->n_chan; i++) {
		const struct onrp_mac_chan *c = &ft->chan[i];

		mac_log(mac, ONRP_MAC_LOG_DBG, "  channel %u: free %u possible %u busy %u, max %d dBm%s",
			c->carrier, c->free, c->possible, c->busy, c->max_dbm,
			c->done ? (i == ix ? "  <- chosen" : "") : "  (not measured)");
	}
	if (ix >= 0) {
		mac_log(mac, ONRP_MAC_LOG_INF, "%s: channel %u (free %u, possible %u, busy %u of %u)",
			ft->rescan ? "re-scan" : "scan", ft->chan[ix].carrier, ft->chan[ix].free,
			ft->chan[ix].possible, ft->chan[ix].busy, ONRP_PHY_SUBSLOTS_PER_FRAME);
	}
	mac_ft_scan_done(mac, ix, now);
}

/* Frames to measure a channel: one, a router's first scan a Cluster
 * Beacon period. */
static uint16_t scan_frames(const struct onrp_mac *mac)
{
	return mac->ft.follow != NULL && !mac->ft.rescan
		       ? (uint16_t)ONRP_MIN(mac->par.cluster_period_frames, UINT16_MAX)
		       : 1U;
}

/* A refused measurement starts a frame later, at most this often. */
#define SCAN_WAIT_FRAMES 50U

/* Measure the current channel (on), or finish. */
static void scan_next(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;

	uint64_t later = 0; /* a refused start: this much later (frames' ticks) */

	while (ft->scan_ix < ft->n_chan) {
		uint64_t t = mac_earliest(mac, now, ONRP_PHY_OP_RSSI) + later;
		uint16_t run = 1;

		if (ft->scan_left == 0) {
			ft->scan_left = scan_frames(mac);
			memset(ft->scan_max, ONRP_PHY_RSSI_NOT_MEASURED, sizeof(ft->scan_max));
		}
		/* While beaconing, and a router's (its PT has a slot): whole
		 * frames without an operation of its own, as many in a row as
		 * there are and it still needs (T3). */
		if (ft->rescan || ft->resv[0].valid) {
			uint32_t f = mac_ft_quiet_frame(mac, t);

			ft->scan_frame = f;
			t = mac_ft_frame_time(mac, f);
			while (run < ft->scan_left &&
			       mac_ft_quiet_frame(mac, mac_ft_frame_time(mac, f + run)) == f + run) {
				run++;
			}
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
		/* A router's PT holds the radio there (its random access, plan
		 * 4.5g): the measurement waits for it, a frame at a time, rather
		 * than the channel going unmeasured. */
		if (err == -EBUSY && later < SCAN_WAIT_FRAMES * ONRP_PHY_FRAME_TICKS) {
			later += ONRP_PHY_FRAME_TICKS;
			continue;
		}
		mac_log(mac, ONRP_MAC_LOG_WRN, "scan: channel %u refused (%d), skipped", r.carrier,
			err);
		ft->scan_left = 0;
		ft->scan_ix++;
		later = 0;
	}
	scan_finish(mac, now);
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

/* A router's cell keeps off the channels of the cells near it (doc/stack/
 * mesh.md section 12): all run on one frame grid, two on a channel
 * collide, and a one-frame scan does not see sparse beacons — its
 * parent's, those its parent named (its own parent's, its routers'), those
 * its PT heard in its last search. */
static bool in_use(const struct onrp_mac *mac, uint16_t carrier)
{
	const struct onrp_mac *pt = mac->ft.follow;

	/* A re-scan: never its own (it is measured for its load, F1), always
	 * its routers' cells (the sink's too). */
	if (mac->state == ONRP_MAC_STATE_BEACON) {
		if (carrier == mac->ft.carrier) {
			return false;
		}
		for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
			if (mac->ft.child[i].used && mac->ft.child[i].cell == carrier) {
				return true;
			}
		}
	}
	if (pt == NULL) {
		return false;
	}
	if (carrier == pt->pt.ft.carrier) {
		return true;
	}
	for (uint8_t i = 0; i < pt->pt.as.avoid.n_ch; i++) {
		if (pt->pt.as.avoid.ch[i] == carrier) {
			return true;
		}
	}
	for (uint8_t i = 0; i < pt->pt.n_cand; i++) {
		if (pt->pt.cand[i].carrier == carrier) {
			return true;
		}
	}
	return false;
}

void mac_ft_scan_start(struct onrp_mac *mac, uint64_t now, bool rescan)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	uint16_t list[ONRP_MAC_CHAN_MAX];
	int n = mac_chan_candidates(onrp_phy_caps(mac->env->phy), onrp_phy_carrier(mac->env->phy),
				    mac->env->random(mac->env->ctx), list, ONRP_MAC_CHAN_MAX);

	/* A router: none its neighbours use (in_use()); all taken: all. */
	int k = 0;

	memset(ft->chan, 0, sizeof(ft->chan));
	for (int pass = 0; pass < 2 && k == 0; pass++) {
		for (int i = 0; i < n; i++) {
			if (pass == 1 || !in_use(mac, list[i])) {
				ft->chan[k].carrier = list[i];
				ft->chan[k++].max_dbm = INT8_MIN;
			}
		}
	}
	n = k;
	ft->n_chan = (uint8_t)n;
	ft->scan_ix = 0;
	ft->scan_retry = 0;
	ft->scan_left = 0;
	ft->rescan = rescan;
	mac->stats.scans++;
	mac_log(mac, ONRP_MAC_LOG_INF,
		"%s: %d channels from %u, %u frame(s) each (free <= %d dBm, possible <= %d dBm)",
		rescan ? "re-scan" : "scan", n, list[0], scan_frames(mac), MAC_RSSI_THRESHOLD_MIN_DBM,
		mac_chan_thr_max(onrp_phy_caps(mac->env->phy), list[0]));
	scan_next(mac, now);
}

void mac_ft_scan_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_ft_state *ft = &mac->ft;

	if (MAC_H_SEQ(evt->handle) != (ft->scan_seq & 0xFFFFFFU) || ft->scan_ix >= ft->n_chan) {
		return;
	}

	struct onrp_mac_chan *ch = &ft->chan[ft->scan_ix];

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
		scan_next(mac, evt->time);
		return;
	}
	if (evt->result == ONRP_PHY_OK) {
		mac_chan_classify(ch, ft->scan_max, ONRP_PHY_SUBSLOTS_PER_FRAME,
				  mac_chan_thr_max(onrp_phy_caps(mac->env->phy), ch->carrier));
		ch->done = true;
	} else if ((evt->result == ONRP_PHY_ERR_LATE || evt->result == ONRP_PHY_ERR_CONFLICT) &&
		   ft->scan_retry < MAC_SCAN_RETRIES) {
		ft->scan_retry++; /* the same frames again, from the next free ones */
		scan_next(mac, evt->time);
		return;
	} else {
		mac_log(mac, ONRP_MAC_LOG_WRN, "scan: channel %u %s, skipped", ch->carrier,
			onrp_phy_result_str(evt->result));
	}
	ft->scan_retry = 0;
	ft->scan_left = 0;
	ft->scan_ix++;
	scan_next(mac, evt->time);
}
