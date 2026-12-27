// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the background scan (TS 103 636-4 5.1.2). Each
 * candidate channel (chan.c) is measured for SCAN_MEAS_DURATION, one
 * frame (7.2). A frame does not see the beacons of cells nearby, which
 * come once in 1-2 s (two cells of other branches on one channel had cut
 * off the end of a hall, simulator): a first scan, a router's or a
 * gateway's, listens on the network's beacon channel first, where they
 * announce their channels (ft_scan_listen.c) — without that channel a
 * router measures each one for a Cluster Beacon period (impl.). Each
 * subslot by its highest RSSI-1 over the measurement (step
 * 3), classified as free / possible / busy; the measurement itself:
 * ft_scan_run.c. No early stop (step 4 is a "may"). Here: the
 * candidates, the choice, and what it starts — the beaconing (ft.c) or,
 * after a re-scan, only a renewed scanStatusValid — and what a scan does
 * that finds no frame to measure in (mac_ft_scan_no_frame()).
 */

#include <stdint.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"


void mac_ft_channel_indicate(struct onrp_mac *mac, const struct onrp_mac_chan *ch)
{
	struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_CHANNEL,
		.channel = {.carrier = mac->ft->carrier, .scanned = mac->ft->scanned},
	};

	if (ch != NULL) {
		ind.channel.channels = mac->ft->n_chan;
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
	struct onrp_mac_ft_state *ft = mac->ft;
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

void mac_ft_scan_finish(struct onrp_mac *mac, uint64_t now)
{
	const struct onrp_mac_ft_state *ft = mac->ft;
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

/* A router's cell keeps off the channels of the cells near it (doc/stack/
 * mesh.md section 12): all run on one frame grid, two on a channel
 * collide, and a one-frame scan does not see sparse beacons — its
 * parent's, those its parent named (its own parent's, its routers'), those
 * its PT heard in its last search. */
static bool in_use(const struct onrp_mac *mac, uint16_t carrier)
{
	const struct onrp_mac *pt = mac->ft->follow;

	/* The network's beacon channel (5.1.5) is no cell's, unless it was
	 * given one by hand. */
	if (carrier != 0U && carrier == mac->cfg.beacon.network_channel &&
	    carrier != mac->ft->carrier) {
		return true;
	}
	/* A re-scan: never its own (it is measured for its load, F1), always
	 * its routers' cells (the sink's too). */
	if (mac->state == ONRP_MAC_STATE_BEACON) {
		if (carrier == mac->ft->carrier) {
			return false;
		}
		for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
			if (mac->ft->child[i].used && mac->ft->child[i].cell == carrier) {
				return true;
			}
		}
	}
	if (pt == NULL) {
		return false;
	}
	if (carrier == pt->pt->ft.carrier) {
		return true;
	}
	for (uint8_t i = 0; i < pt->pt->as.avoid.n_ch; i++) {
		if (pt->pt->as.avoid.ch[i] == carrier) {
			return true;
		}
	}
	for (uint8_t i = 0; i < pt->pt->n_cand; i++) {
		if (pt->pt->cand[i].carrier == carrier) {
			return true;
		}
	}
	return false;
}

bool mac_ft_scan_gave_up(const struct onrp_mac *mac)
{
	return mac->ft->scan_wait && mac->ft->scan_tries >= MAC_SCAN_TRIES;
}

/* A router's first scan did not run this time: again after
 * MAC_SCAN_AGAIN_MS, MAC_SCAN_TRIES times in all. Then no more: nothing
 * of the FT's is on the radio or on its timer, its PT sees it and gives
 * the role back, and the node stops this FT (pt_route.c). */
static void first_scan_later(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;

	ft->scan_wait = true;
	ft->scan_tries++;
	if (mac_ft_scan_gave_up(mac)) {
		return;
	}
	ft->scan_again = now + ONRP_PHY_MS_TO_TICKS(MAC_SCAN_AGAIN_MS);
	mac->env->timer_start(mac->env->ctx, ft->scan_again);
}

/* No whole frame without work of its own in reach (ft_quiet.c): the scan
 * does not measure now, and time moves on.
 *  - A re-scan is left out this time and counted: the cell runs on as it
 *    is, on the channel it has, and the next one is due when another
 *    scanStatusValid has passed. A change of channel it was to choose
 *    (mv_want) is off with it, and can be asked for again.
 *  - A router's first scan: no cell (rule T3), logged and counted as where
 *    no plan fits its PT's slot (ft_plan.c). It has no channel, so its PT
 *    does not say it routes and its parent's ask lapses (ft_route.c). It
 *    tries again with its PT's times as they are then (a new slot may
 *    leave a frame), and its PT associates meanwhile as a node without a
 *    cell does (pt_assoc.c). */
void mac_ft_scan_no_frame(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	unsigned int reach = (unsigned int)mac_ft_quiet_reach(mac);

	if (ft->rescan) {
		mac_log(mac, ONRP_MAC_LOG_WRN,
			"re-scan: no frame without work of its own in the next %u, left out%s",
			reach, ft->mv_want ? ": no change of channel" : "");
		ft->rescan = false;
		ft->mv_want = false;
		ft->scan_again = now + ONRP_PHY_MS_TO_TICKS(MAC_SCAN_STATUS_VALID_MS);
		mac->stats.scan_skip++;
		return;
	}
	mac->stats.plan_err++;
	mac_log(mac, ONRP_MAC_LOG_ERR,
		"router: its PT's times leave no whole frame in the next %u to scan in, "
		"no cell (T3)", reach);
	first_scan_later(mac, now);
}

void mac_ft_scan_again(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;

	if (mac_ft_scan_gave_up(mac)) {
		return; /* woken for something else: no further try */
	}
	if (now < ft->scan_again) {
		mac->env->timer_start(mac->env->ctx, ft->scan_again); /* woken for something else */
		return;
	}
	mac_ft_follow_prepare(mac, now); /* its PT's times as they are now */
	if (!ft->resv[1].valid) {
		/* Its PT has no parent now, so there is no grid to keep its
		 * times free on, and the radio is its PT's, which searches:
		 * no scan off the grid. A try all the same. */
		mac_log(mac, ONRP_MAC_LOG_WRN, "router: its PT has no parent, no scan now");
		first_scan_later(mac, now);
		return;
	}
	ft->scan_wait = false;
	mac_ft_scan_next(mac, now);
}

void mac_ft_scan_start(struct onrp_mac *mac, uint64_t now, bool rescan)
{
	struct onrp_mac_ft_state *ft = mac->ft;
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
	ft->scan_wait = false;
	ft->scan_tries = 0;
	ft->rescan = rescan;
	mac_ft_scan_listen_begin(mac); /* a first scan: the beacon channel first */
	mac->stats.scans++;
	mac_log(mac, ONRP_MAC_LOG_INF,
		"%s: %d channels from %u, %u frame(s) each (free <= %d dBm, possible <= %d dBm)",
		rescan ? "re-scan" : "scan", n, list[0], mac_ft_scan_frames(mac),
		MAC_RSSI_THRESHOLD_MIN_DBM, mac_chan_thr_max(onrp_phy_caps(mac->env->phy), list[0]));
	mac_ft_scan_next(mac, now);
}
