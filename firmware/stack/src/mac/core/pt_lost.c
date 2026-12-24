// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the next parent (doc/stack/mesh.org sections 4
 * and 6).
 *
 *  - Backups: of the FTs a search pass heard, the two it would have
 *    taken next (pt_select.c, the same rules) are kept with the choice.
 *    The first pass after a loss listens on their channels first; if one
 *    of them is heard there, it is taken at once (a Cluster Beacon period
 *    each, 2 s) instead of after the whole pass (22 s). After an FT that
 *    gave no valid answer a pass ends early only for one the node knows
 *    (pt_trust.c), else it hears them all.
 *  - The last parent's channel comes next, in every pass, taken at once
 *    as theirs: a parent that restarts (a gateway's update, a power cut)
 *    is back there, and a random place in the pass found it up to a pass
 *    later (simulator, gateway restart: 46 s for a 10 s outage).
 *  - A pass that found nothing: the next one at once — it asks for a
 *    router in it (pt_ask.c) — then a pause of one pass, doubling each
 *    time up to mesh.search_pause_max_s (0: none), drawn between half and
 *    the whole of that (rule N1, as RPL-lite's timers). Without them a
 *    node that finds nothing for long would keep its receiver on all the
 *    time. A node on mains has nothing to save and searches on without
 *    them (onrp_mac_search_on_set()): it is back as soon as its parent is.
 *    Each pass starts at a random channel (N1).
 *  - A parent without room (it refused the node, or released it): the
 *    node needs a router there. With the network's beacon channel it
 *    waits for one in short passes — that channel, where the new router
 *    announces itself, and the full parent's, where those that may
 *    route hear its ask (pt_ask.c) — at once and without a pause, for
 *    twice the time a router takes to come up (its parent's ask at its
 *    next keep-alive, its scan of every channel, its Network Beacon).
 *    Then as any search. (Before: a pass over every channel first, the
 *    ask from the second one on, a pause from the third.)
 *  - A loop (rule L1, 4): the data service saw an uplink of its own come
 *    back up through its children (net_fwd.c). The PT leaves its parent
 *    and searches; its FT says "no route" meanwhile, so rule L1, 3 keeps
 *    it out of its own branch.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define SHIFT_MAX 20U

void mac_pt_backups_take(struct onrp_mac *mac, int chosen)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint32_t skip = 1U << chosen;

	pt->n_backup = 0;
	while (pt->n_backup < ONRP_MAC_BACKUPS) {
		int b = mac_pt_pick(mac, skip);

		if (b < 0 || mac_pt_trust(mac, pt->cand[b].long_id) == MAC_TRUST_DOUBT) {
			break; /* the doubted ones come last */
		}
		skip |= 1U << b;
		if (pt->cand[b].network_id == pt->cand[chosen].network_id) {
			pt->backup[pt->n_backup++] = pt->cand[b];
		}
	}
}

/* Channel c to place `at` (not before it): 1 if moved. */
static uint8_t to_front(struct onrp_mac_pt_state *pt, uint8_t at, uint16_t c)
{
	for (uint8_t j = at; c != 0 && j < pt->n_chan; j++) {
		if (pt->chan[j] == c) {
			pt->chan[j] = pt->chan[at];
			pt->chan[at] = c;
			return 1;
		}
	}
	return 0;
}

void mac_pt_no_room(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint64_t frames = (uint64_t)mac->cfg.keepalive.ul_period_s * 100U +
			  (uint64_t)pt->n_chan * mac->par.cluster_period_frames +
			  mac->par.network_period_frames;

	pt->parent_id = 0; /* it does not count the node any more */
	pt->full_id = pt->ft.long_id;
	pt->full_ch = pt->ft.carrier;
	pt->wait_until = 0;
	if (mac->cfg.beacon.network_channel != 0U && mac->cfg.mesh.routers_per_parent != 0U) {
		pt->wait_until = now + 2U * frames * ONRP_PHY_FRAME_TICKS;
		mac_log(mac, ONRP_MAC_LOG_INF,
			"PT: 0x%08x has no room: asks for a router there, waits for it %u s",
			(unsigned int)pt->full_id, (unsigned int)(2U * frames / 100U));
	}
}

bool mac_pt_waits(const struct onrp_mac *mac)
{
	return mac->pt->wait_until != 0U && mac_now(mac) < mac->pt->wait_until;
}

void mac_pt_search_order(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint16_t c[ONRP_MAC_CHAN_MAX];
	uint32_t r = pt->n_chan > 1U ? mac->env->random(mac->env->ctx) % pt->n_chan : 0U;

	/* Rule N1: nodes that lost their parent together (a gateway restart,
	 * a power cut) do not search in step. */
	for (uint8_t i = 0; i < pt->n_chan; i++) {
		c[i] = pt->chan[(i + r) % pt->n_chan];
	}
	for (uint8_t i = 0; i < pt->n_chan; i++) {
		pt->chan[i] = c[i];
	}
	pt->n_first = 0;
	/* The network's beacon channel (5.1.5): every parent in range is
	 * heard there within one Network Beacon period. */
	pt->n_first += to_front(pt, pt->n_first, mac->cfg.beacon.network_channel);
	/* Backups: only the first pass after a loss. */
	for (uint8_t b = 0; pt->passes == 0 && b < pt->n_backup; b++) {
		pt->n_first += to_front(pt, pt->n_first, pt->backup[b].carrier);
	}
	if (pt->n_first != 0) {
		mac_log(mac, ONRP_MAC_LOG_INF, "PT: its backups' channels first (%u)", pt->n_first);
	}
	/* Waiting for a router: the full parent's, to ask there. */
	pt->n_first += to_front(pt, pt->n_first, mac_pt_waits(mac) ? pt->full_ch : 0U);
	pt->n_first += to_front(pt, pt->n_first, pt->parent_carrier);
}

bool mac_pt_backups_done(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_state *pt = mac->pt;
	int b;

	if (pt->n_first == 0 || pt->ch_ix != pt->n_first) {
		return false;
	}
	if (mac_pt_waits(mac)) {
		return true; /* for a router: these channels only */
	}
	/* After an FT that gave no valid answer: only for one it knows. */
	b = mac_pt_pick(mac, 0);
	return b >= 0 && mac_pt_trust_rank(mac, pt->cand[b].long_id) <= MAC_TRUST_BACKUP;
}

uint64_t mac_pt_search_pass(const struct onrp_mac *mac)
{
	return (uint64_t)mac->pt->n_chan * (mac->par.cluster_period_frames + MAC_SEARCH_EXTRA_FRAMES) *
	       ONRP_PHY_FRAME_TICKS;
}

uint64_t mac_pt_search_pause(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_state *pt = mac->pt;
	uint64_t max = ONRP_PHY_MS_TO_TICKS((uint64_t)mac->cfg.mesh.search_pause_max_s * 1000U);
	uint64_t pass = mac_pt_search_pass(mac);
	uint64_t p, r;

	if (max == 0 || pt->passes < 2U || mac->search_on) {
		return 0;
	}
	p = ONRP_MIN(pass << ONRP_MIN(pt->passes - 2U, SHIFT_MAX), max);
	/* 64 bits of random: 600 s are 4e10 ticks. */
	r = ((uint64_t)mac->env->random(mac->env->ctx) << 32) | mac->env->random(mac->env->ctx);
	return p / 2U + r % (p / 2U + 1U); /* N1 */
}

int onrp_mac_parent_leave(struct onrp_mac *mac)
{
	if (mac == NULL || MAC_FT(mac) || !mac->running) {
		return -EINVAL;
	}
	if (mac->state != ONRP_MAC_STATE_SYNCED || mac->pt->as.state != ONRP_MAC_ASSOC_DONE) {
		return -EALREADY;
	}
	mac->stats.loops++;
	mac_log(mac, ONRP_MAC_LOG_WRN, "PT: a loop through 0x%08x: leaves it (rule L1)",
		(unsigned int)mac->pt->ft.long_id);
	mac_pt_search(mac, mac_now(mac));
	return 0;
}
