// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: when its FT counts as gone, by its answers (TS 103 636-4
 * 5.8.7 leaves it to the implementation; doc/stack/mesh.org section 5).
 *
 *  - An answer is missing: the node sends in every occurrence until its
 *    FT answers again, a keep-alive when it has nothing else
 *    (pt_harq.c) — a parent that is there is heard again within the time
 *    the loss takes.
 *  - In doubt, with loss.max_missed answers missing in a row: its SDUs
 *    wait, and the TB under way goes again without counting against
 *    harq.max_retx — a fade costs no data.
 *  - Gone: in doubt, and no answer for loss.max_missed of its Cluster
 *    Beacon periods, 6 s with the defaults — the time a node that follows
 *    the beacons takes (pt_cb.c). A slot every few frames has that many
 *    answers missing within one fade; a link that still carries data is
 *    lossy, not gone, and its cost says so (mesh.org section 3).
 *  - A Cluster Beacon missed while its answers keep the grid (a router,
 *    pt_cb.c) counts as the first appointment missed: the node asks at
 *    once, and a parent that is off is noticed that time after its first
 *    missing beacon, not after the node's next uplink.
 *  - The uplink watch: no uplink answered for loss.unanswered_after
 *    keep-alive periods.
 *  - The link's counter at its end (S1, onrp/mac/sec.h): lost at once.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

bool mac_pt_in_doubt(const struct onrp_mac *mac)
{
	return mac->pt->d.missed >= mac->cfg.loss.max_missed;
}

static void missed(struct onrp_mac_pt_data *d, uint64_t now)
{
	if (d->missed == 0U) {
		d->miss_at = now;
	}
	d->missed += d->missed < UINT8_MAX;
}

void mac_pt_loss_beacon(struct onrp_mac *mac, uint64_t now)
{
	if (mac->pt->d.missed == 0U) {
		missed(&mac->pt->d, now);
	}
}

bool mac_pt_loss_missed(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_data *d = &mac->pt->d;
	uint64_t silence =
		(uint64_t)mac->cfg.loss.max_missed * mac->pt->period * ONRP_PHY_FRAME_TICKS;

	missed(d, now);
	return mac_pt_in_doubt(mac) && now - d->miss_at >= silence;
}

/* The uplink watch (impl.): a node with a slot whose uplinks have not been
 * answered for loss.unanswered_after keep-alive periods — held back (on
 * the bench: a stopped cell's stale state), or sent to a parent that
 * forgot it — counts its link as lost and searches. Before, a node that
 * sent nothing never missed an answer and never noticed. ka_frame is the
 * last answer plus one period. */
uint64_t mac_pt_ul_deadline(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;

	if (mac->state != ONRP_MAC_STATE_SYNCED || as->state != ONRP_MAC_ASSOC_DONE ||
	    !as->alloc.valid) {
		return 0;
	}
	return mac_pt_frame_start(mac, mac->pt->d.ka_frame + ((uint32_t)mac->cfg.loss.unanswered_after - 1U) *
							     mac_ul_period_frames(mac));
}

void mac_pt_ul_watch(struct onrp_mac *mac, uint64_t now)
{
	uint64_t at = mac_pt_ul_deadline(mac);

	/* S1, 5.9.1.1: the link's counter is at its end (onrp/mac/sec.h) —
	 * nothing can be sealed for this parent any more, not even a
	 * release. The link ends as a lost one; the next association draws
	 * a new counter (pt_data.c). */
	if ((mac->pt->as.state == ONRP_MAC_ASSOC_DONE ||
	     mac->pt->as.state == ONRP_MAC_ASSOC_RELEASING) &&
	    onrp_sec_tx_spent(&mac->pt->as.tx)) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: the link's counter with 0x%08x is at its "
			"end: lost", (unsigned int)mac->pt->ft.long_id);
		mac_pt_sync_lost(mac, 0, now);
		return;
	}
	if (at == 0U || !mac_due(mac, at, now)) {
		return;
	}
	mac->stats.data.ul_stuck++;
	mac_log(mac, ONRP_MAC_LOG_WRN,
		"PT: no uplink to 0x%08x answered for %u keep-alive periods: lost",
		(unsigned int)mac->pt->ft.long_id, mac->cfg.loss.unanswered_after);
	mac_pt_sync_lost(mac, 0, now);
}
