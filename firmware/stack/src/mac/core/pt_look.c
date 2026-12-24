// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the PT of a router: looking around for a better parent
 * (TS 103 636-4 5.7; doc/stack/mesh.org section 7).
 *
 *  - Who: a router with its parent, while mesh.scan_interval_s is not 0.
 *    Leaves never: for a node that sleeps the receiver time costs more
 *    than a better parent saves.
 *  - A look: one channel — in turn, from a random one — every
 *    scan_interval_s / channels (drawn between half and one and a half
 *    of that, rule N1), for one Cluster Beacon period + 2 frames, in the
 *    time its cell leaves (claims, rule T3 a), in parts. Every FT of the
 *    network heard is noted (pt_select.c); the cheapest two become its
 *    backups (section 6, pt_look_eval.c).
 *  - A cheaper FT is measured in its next Cluster Beacons
 *    (pt_look_eval.c), then asked, and the router moves if it takes it
 *    (pt_try.c).
 *  - Windows: the PT's RX kind with LOOK_SEQ in the sequence (the four
 *    kind bits are all taken).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

/* A stretch of a look window worth opening: a beacon fits (T3 a). */
#define PART_MIN (8U * (uint64_t)ONRP_PHY_SUBSLOT_TICKS)

static uint64_t dwell(const struct onrp_mac *mac)
{
	return (uint64_t)(mac->par.cluster_period_frames + MAC_SEARCH_EXTRA_FRAMES) *
	       ONRP_PHY_FRAME_TICKS;
}

bool mac_pt_look_may(const struct onrp_mac *mac)
{
	const struct onrp_mac *ft = MAC_CELL(mac);
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;

	return mac->cfg.mesh.scan_interval_s != 0 && ft != NULL && ft->running &&
	       ft->state == ONRP_MAC_STATE_BEACON && ft->ft->resv[0].valid &&
	       mac->state == ONRP_MAC_STATE_SYNCED && as->state == ONRP_MAC_ASSOC_DONE &&
	       as->mode_change == MAC_MODE_NONE && !mac->pt->look.moving && mac->pt->n_chan != 0;
}

bool mac_pt_look_busy(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_look *lk = &mac->pt->look;

	return lk->open || lk->end != 0 || lk->tgt.long_id != 0;
}

/* The time to the next look: every channel within scan_interval_s, at
 * most half the time listening; drawn (N1). */
uint64_t mac_pt_look_spacing(const struct onrp_mac *mac)
{
	uint64_t p = ONRP_PHY_MS_TO_TICKS((uint64_t)mac->cfg.mesh.scan_interval_s * 1000U) /
		     ONRP_MAX(mac->pt->n_chan, 1U);
	uint64_t r = ((uint64_t)mac->env->random(mac->env->ctx) << 32) |
		     mac->env->random(mac->env->ctx);

	p = ONRP_MAX(p, 2U * dwell(mac));
	return p / 2U + r % p;
}

bool mac_pt_look_open(struct onrp_mac *mac, uint64_t s, uint64_t e)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	mac_pt_lis_before(mac, s); /* always listening ends first */
	mac_pt_win_before(mac, s); /* ... the broadcast window's RX */
	lk->seq = (lk->seq + 1U) & (MAC_LOOK_SEQ - 1U);

	const struct onrp_phy_rx rx = {
		.start_time = s,
		.handle = MAC_HANDLE(mac, MAC_H_PT_RX, MAC_LOOK_SEQ | lk->seq),
		.duration = (uint32_t)(e - s),
		.carrier = lk->carrier,
		.mode = ONRP_PHY_RX_CONTINUOUS,
		.receiver_filter = 0, /* beacons: no Receiver ID */
	};

	lk->open = onrp_phy_rx(mac->env->phy, &rx) == 0;
	if (!lk->open) {
		mac->stats.data.win_err++; /* its claim said the radio was free */
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: look-around window refused");
	}
	return lk->open;
}

/* The next part of the look, or its end. */
static void part(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;
	uint64_t t = mac_earliest(mac, now, ONRP_PHY_OP_RX), e = lk->end;

	if (t + PART_MIN > e ||
	    !mac_pt_cell_claim(mac, MAC_CLAIM_WIN, t, e, PART_MIN, &t, &e) ||
	    !mac_pt_look_open(mac, t, e)) {
		lk->end = 0;
		mac_pt_look_judge(mac, now);
	}
}

static void start(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	struct onrp_mac_pt_look *lk = &pt->look;

	lk->carrier = pt->chan[lk->ch++ % pt->n_chan];
	lk->end = mac_earliest(mac, now, ONRP_PHY_OP_RX) + dwell(mac);
	pt->n_cand = 0; /* this look's FTs (the search's table, unused now) */
	mac->stats.looks++;
	mac_log(mac, ONRP_MAC_LOG_DBG, "PT: looks around on channel %u", lk->carrier);
	part(mac, now);
}

void mac_pt_look_stop(struct onrp_mac *mac)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	if (lk->open) {
		(void)onrp_phy_cancel(mac->env->phy,
				      MAC_HANDLE(mac, MAC_H_PT_RX, MAC_LOOK_SEQ | lk->seq));
		lk->seq++; /* its end is ignored */
		lk->open = false;
	}
	mac_pt_try_stop(mac);
	if (lk->moving) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: its parent lost before the move to 0x%08x",
			(unsigned int)lk->tgt.long_id);
	}
	lk->moving = false;
	lk->end = 0;
	lk->wake = 0;
	lk->tgt.long_id = 0;
}

void mac_pt_look_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	if (lk->moving) {
		mac_pt_try_tick(mac, now); /* the old parent's release */
		return;
	}
	if (!mac_pt_look_may(mac)) {
		if (mac_pt_look_busy(mac)) {
			mac_pt_look_stop(mac);
		}
		lk->wake = 0;
		return;
	}
	if (lk->trying) {
		mac_pt_try_tick(mac, now);
		return;
	}
	if (lk->open || lk->end != 0) {
		return;
	}
	if (lk->wake == 0 && lk->tgt.long_id == 0) {
		if (lk->ch == 0) {
			lk->ch = (uint8_t)(mac->env->random(mac->env->ctx) % mac->pt->n_chan); /* N1 */
		}
		lk->wake = now + mac_pt_look_spacing(mac);
		return;
	}
	if (!mac_due(mac, lk->wake, now)) {
		return;
	}
	lk->wake = 0;
	if (lk->tgt.long_id != 0) {
		mac_pt_look_measure(mac, now);
	} else {
		start(mac, now);
	}
}

static void on_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;
	struct mac_beacon b;
	struct onrp_mac_hdr hdr;

	if (rx->truncated || mac_rx_decode(rx->data, rx->len, onrp_phy_network_id(mac->env->phy),
					   false, &hdr, &b) != 0 || b.kind == 0) {
		return;
	}
	b.network_id = (hdr.nid_msb24 << 8) | rx->plcf.short_network_id;
	mac_pt_seen(mac, &b, rx, lk->carrier);
	if (lk->tgt.long_id != 0 && b.ft_long_id == lk->tgt.long_id &&
	    b.kind == ONRP_MAC_BEACON_CLUSTER) {
		mac_pt_look_heard(mac);
	}
}

void mac_pt_look_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	if (MAC_H_SEQ(evt->handle) != (MAC_LOOK_SEQ | lk->seq)) {
		return; /* one it stopped */
	}
	if (evt->type == ONRP_PHY_EVT_RX) {
		on_rx(mac, &evt->rx);
		return;
	}
	if (evt->type != ONRP_PHY_EVT_OP_DONE) {
		return;
	}
	lk->open = false;
	if (!mac_ran(evt->result) && evt->result != ONRP_PHY_ERR_CANCELED) {
		mac->stats.data.win_err++;
	}
	if (lk->end != 0 && evt->time + PART_MIN < lk->end) {
		part(mac, evt->time); /* more of this channel (T3 a) */
	} else if (lk->end != 0) {
		lk->end = 0;
		mac_pt_look_judge(mac, evt->time);
	} else {
		mac_pt_look_measured(mac, evt->time);
	}
	mac_pt_timer_arm(mac);
}
