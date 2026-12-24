// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the FTs heard during a search pass and the choice
 * (TS 103 636-4 5.1.4, rule A1 in doc/architecture.org):
 *
 *  1. Only Cluster Beacons give the grid; a Network Beacon gives the
 *     channel and time of the next one (5.1.4 step 5).
 *  2. RSSI-2 >= MIN_SENSITIVITY_LEVEL + MIN_QUALITY (step 2);
 *     MIN_QUALITY from the FT's Cluster Beacon.
 *  3. Of those: the lowest own route cost through it ("calculate its
 *     own route cost to detected RDs": its Route Info IE's cost + the
 *     link's, estimated from the beacon, + the node's own cost;
 *     mesh_cost.c), then the highest RSSI-2 (step 3, A1: no Load
 *     Info). An FT without a Route Info IE ranks behind every one with
 *     it (impl.).
 *  4. None passes 2: the highest RSSI-2 (step 4, "may").
 *  Before all of this, what the node knows of an FT (pt_trust.c): one
 *  that gave no valid answer lately comes last; after such a one, its last
 *  proven parent and its backups come first, then an unknown one is drawn.
 *  The table (ONRP_MAC_CAND_MAX) full: one the node knows more of takes the
 *  place of one it knows less of.
 *  Never (rule L1, doc/stack/mesh.org section 4): an FT that says "no
 *  route" (255); its own FT's child; while its own FT says "no route",
 *  until that has reached every possible level below it (noroute_wait()),
 *  an FT whose cost is higher than its own was before — that one could be
 *  below it.
 *  Never either: the FT ignored by hand (onrp_mac_pt_ignore_set(),
 *  development); an FT that refused or released it, until its rejectTime
 *  is over (5.8.5).
 *  A pledge (onrp_mac_pledge_set()) takes only FTs whose last beacon
 *  announced joining with the CoJP endpoint (J1, TS 103 874-2 7.2.1.4);
 *  searching every network it notes FTs by Network ID and Long
 *  RD ID and skips the networks it excludes (5.1.4). A member's pledge
 *  (search.member: its own network, its key pinned) takes any FT of it:
 *  its way back in after a key change it missed, also while joining is
 *  closed (K2).
 */

#include <limits.h>

#include <onrp/mac/codes.h>
#include <onrp/mac/core.h>

#include "assoc_priv.h"

/* MIN_SENSITIVITY_LEVEL (TS 103 636-4 5.1.4): the reference sensitivity
 * of TS 103 636-2 Table 7.2-1, bands 1-12/22-24 at 1.728 MHz: -99.7 dBm.
 * In 0.1 dB, so RSSI-2 (0.5 dB steps) compares exactly. */
#define MIN_SENSITIVITY_DDB (-997)

bool mac_pt_search_any(const struct onrp_mac *mac)
{
	return mac->pledge && mac->pledge_search.any && mac->state == ONRP_MAC_STATE_SEARCH;
}

static bool excluded(const struct onrp_mac *mac, uint32_t network_id)
{
	const struct onrp_mac_pledge_search *s = &mac->pledge_search;

	for (unsigned int i = 0; mac->pledge && i < s->n_exclude; i++) {
		if (s->exclude[i] == network_id) {
			return true;
		}
	}
	return false;
}

static struct onrp_mac_ft_seen *slot_for(struct onrp_mac *mac, uint32_t network_id,
					 uint32_t long_id)
{
	struct onrp_mac_pt_state *pt = mac->pt;

	for (int i = 0; i < pt->n_cand; i++) {
		if (pt->cand[i].long_id == long_id && pt->cand[i].network_id == network_id) {
			return &pt->cand[i];
		}
	}

	struct onrp_mac_ft_seen *c = pt->n_cand < ONRP_MAC_CAND_MAX ? &pt->cand[pt->n_cand++]
								     : mac_pt_trust_place(mac, long_id);

	if (c == NULL) {
		return NULL;
	}
	*c = (struct onrp_mac_ft_seen){.network_id = network_id, .long_id = long_id,
				       .min_quality = mac->par.min_quality_code,
				       .harq_delay = ONRP_PHY_HARQ_DELAY_DEFAULT};
	return c;
}

void mac_pt_seen(struct onrp_mac *mac, const struct mac_beacon *b,
		 const struct onrp_phy_rx_info *rx, uint16_t carrier)
{
	struct onrp_mac_ft_seen *c;

	if (excluded(mac, b->network_id)) {
		return;
	}
	c = slot_for(mac, b->network_id, b->ft_long_id);
	if (c == NULL) {
		mac_log(mac, ONRP_MAC_LOG_DBG, "PT: FT 0x%08x not noted (table full)",
			(unsigned int)b->ft_long_id);
		return;
	}
	c->short_id = rx->plcf.transmitter_id;
	c->rssi_2 = rx->rssi_2;
	c->mcs = rx->plcf.mcs;
	c->route_cost = b->has_route ? b->route.route_cost : ONRP_MAC_ROUTE_COST_NONE;
	c->route_sink = b->has_route ? b->route.sink_addr : 0U;
	c->app_seq = 0U; /* its CDC's number: from its unicast answers only (C1) */
	if (b->has_token) {
		c->has_nonce = true;
		c->nonce = b->nonce;
	}
	if (b->has_cap) {
		c->harq_delay = b->cap.harq_fb_delay;
	}
	c->joining = b->joining; /* both beacons carry it while open */
	/* ... and how full it is (Load Info IE, rule A1); a Cluster Beacon
	 * without it: not full, as far as the node knows. */
	if (b->has_load) {
		c->full = onrp_mac_load_count(b->load.ft_share, b->load.max_assoc) +
				  (b->load.has_pt ? onrp_mac_load_count(b->load.pt_share,
								       b->load.max_assoc)
						  : 0U) >=
			  b->load.max_assoc;
	} else if (b->kind == ONRP_MAC_BEACON_CLUSTER) {
		c->full = false;
	}
	if (b->kind == ONRP_MAC_BEACON_CLUSTER) {
		c->has_rach = b->has_rach;
		c->rach = b->rach;
		c->carrier = carrier;
		c->has_cb = true;
		c->cb_stf = rx->stf_time;
		c->sfn = b->cb.sfn;
		c->cb_period = b->cb.cb_period;
		c->min_quality = b->cb.min_quality;
		return;
	}
	/* Network Beacon: where and when its next Cluster Beacon is. */
	c->has_next = true;
	c->next_cb = rx->stf_time + ONRP_PHY_US_TO_TICKS(b->nb.time_to_next_us);
	c->next_age = b->nb.time_to_next_us / 10000U;
	if (!c->has_cb) {
		c->carrier = b->nb.next_cluster_channel != 0 ? b->nb.next_cluster_channel : carrier;
		c->cb_period = b->nb.cb_period;
	}
}

static bool quality_ok(const struct onrp_mac_ft_seen *c)
{
	int32_t q = 0;

	(void)onrp_mac_code_value(ONRP_MAC_CODE_QUALITY_DB, c->min_quality, &q);
	return 5 * (int32_t)c->rssi_2 >= MIN_SENSITIVITY_DDB + 10 * (int32_t)q;
}

/* Within WEAK_DB of the quality line (impl.: "near MinQuality",
 * doc/stack/mesh.org section 3). */
#define WEAK_DB 6

bool mac_rssi_weak(uint8_t min_quality, int16_t rssi_2)
{
	int32_t q = 0;

	(void)onrp_mac_code_value(ONRP_MAC_CODE_QUALITY_DB, min_quality, &q);
	return 5 * (int32_t)rssi_2 < MIN_SENSITIVITY_DDB + 10 * (q + WEAK_DB);
}

bool mac_pt_ft_weak(const struct onrp_mac_ft_seen *c)
{
	return mac_rssi_weak(c->min_quality, c->rssi_2);
}

/* a before b among FTs that pass the quality check (A1). */
static bool preferred(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *a,
		      const struct onrp_mac_ft_seen *b)
{
	uint16_t ca = mac_pt_cost_through(mac, a, false);
	uint16_t cb = mac_pt_cost_through(mac, b, false);

	if (ca != cb) {
		return ca < cb;
	}
	return a->rssi_2 > b->rssi_2;
}

/* An FT ignored by hand (development, onrp_mac_pt_ignore_set()): the one
 * named, or with the broadcast ID every gateway: an FT whose Route Info IE
 * names itself as the sink (6.4.3.2); a router names the gateway. */
static bool ignored(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *c)
{
	if (mac->ignore_ft == ONRP_MAC_LONG_ID_BROADCAST) {
		return c->route_cost != ONRP_MAC_ROUTE_COST_NONE && c->route_sink == c->long_id;
	}
	return mac->ignore_ft != 0U && c->long_id == mac->ignore_ft;
}

/* Rule L1: how long "no route" takes at most to the last level below the
 * cell, mesh.router_max_cost / 8 of them. Each hears it in the next Cluster
 * Beacon and asks its parent, which says it sealed (pt_word.c): in a
 * router's slots, two for a parent that has to be asked twice, one more
 * for an answer lost (impl.). */
static uint64_t noroute_wait(const struct onrp_mac *ft)
{
	const struct onrp_airtime_who router = {.ft_mode = true};
	const struct onrp_airtime_profile *pol;
	struct onrp_airtime_link lk;

	mac_airtime_link(ft, &router, &pol, &lk);
	return (uint64_t)(ft->cfg.mesh.router_max_cost / 8U) *
	       (ft->par.cluster_period_frames + 3U * lk.repetition) * ONRP_PHY_FRAME_TICKS;
}

bool mac_pt_allowed(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *c)
{
	const struct onrp_mac *ft = MAC_CELL(mac);

	if (c->route_cost == ONRP_MAC_ROUTE_COST_NO || ignored(mac, c)) {
		return false; /* no route; ignored by hand */
	}
	/* 5.8.5: no request to an FT before its rejectTime is over. Another
	 * parent until then; none heard: it asks for a router (pt_ask.c). */
	if (mac->pt->as.hold_ft == c->long_id && mac->pt->as.hold_until > mac_now(mac)) {
		return false;
	}
	if (ft == NULL || !ft->running) {
		return true; /* nothing below it */
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (ft->ft->child[i].used && ft->ft->child[i].long_id == c->long_id) {
			return false;
		}
	}
	return ft->ft->noroute_at == 0 || c->route_cost <= ft->ft->last_cost ||
	       mac_now(mac) - ft->ft->noroute_at >= noroute_wait(ft);
}

/* Its Load Info says no room (6.4.3.10; rule A1): such an FT comes after
 * every other one — it would refuse, and the node would look again
 * (5.8.5). Not the node's last parent, which counts the node itself and
 * takes it back; and with no other FT heard it is asked all the same (a
 * node after a restart is still counted there too). */
static bool no_room(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *c)
{
	return c->full && c->long_id != mac->pt->parent_id;
}

unsigned int mac_pt_class(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *c)
{
	return 4U * (unsigned int)mac_pt_trust_rank(mac, c->long_id) + (no_room(mac, c) ? 2U : 0U) +
	       (quality_ok(c) ? 0U : 1U);
}

int mac_pt_pick(const struct onrp_mac *mac, uint32_t skip)
{
	const struct onrp_mac_pt_state *pt = mac->pt;
	unsigned int best_class = UINT_MAX;
	int best = -1;

	for (int i = 0; i < pt->n_cand; i++) {
		const struct onrp_mac_ft_seen *c = &pt->cand[i];
		unsigned int k = mac_pt_class(mac, c);

		if ((skip & (1U << i)) != 0 || (!c->has_cb && !c->has_next) ||
		    (mac->pledge && !mac->pledge_search.member && !c->joining) ||
		    !mac_pt_allowed(mac, c)) {
			continue;
		}
		if (c->full && c->long_id == pt->full_id) {
			continue; /* it had no room for the node, and still says so */
		}
		if (k > best_class ||
		    (k == best_class && !(quality_ok(c) ? preferred(mac, c, &pt->cand[best])
							 : c->rssi_2 > pt->cand[best].rssi_2))) {
			continue;
		}
		best = i;
		best_class = k;
	}
	return best;
}

int mac_pt_choose(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_state *pt = mac->pt;
	int best = mac_pt_trust_draw(mac, mac_pt_pick(mac, 0));

	if (best >= 0) {
		const struct onrp_mac_ft_seen *c = &pt->cand[best];

		mac_log(mac, ONRP_MAC_LOG_INF,
			"PT: %u FT(s) heard, chose 0x%08x of network 0x%08x on channel %u (cost %u, "
			"ours %u, RSSI %d dBm%s)",
			pt->n_cand, (unsigned int)c->long_id, (unsigned int)c->network_id,
			c->carrier, c->route_cost, mac_pt_cost_through(mac, c, false),
			c->rssi_2 / 2, quality_ok(c) ? "" : ", below MIN_QUALITY");
	}
	return best;
}
