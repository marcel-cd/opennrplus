// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: status and text of data on the allocation (4.2f) — the
 * counters, T2 (the last correction; the PT's grid error at its last
 * corrected uplink, the largest since the association), the link HPC,
 * the data indications. Plain C, no 64-bit printf conversions.
 */

#include <stdio.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

static int ns(int32_t ticks)
{
	return (int)((int64_t)ticks * 1000000 / (int64_t)ONRP_PHY_TICKS_PER_MS);
}

void mac_status_data(const struct onrp_mac *mac, struct onrp_mac_status *st)
{
	struct onrp_mac_data_status *x = &st->data;

	*x = (struct onrp_mac_data_status){0};
	if (mac->role == ONRP_MAC_ROLE_FT) {
		x->t2_valid = mac->ft.t2_valid;
		x->t2_corr = mac->ft.t2_last;
		for (unsigned int i = 0; i < ONRP_MAC_DL_QUEUE; i++) {
			x->queued += mac->ft.dlq[i].used;
		}
		return;
	}

	const struct onrp_mac_pt_data *d = &mac->pt.d;
	uint64_t now = mac_now(mac);

	x->link = d->link;
	x->t2_only = mac_pt_t2_follows(mac);
	x->t2_valid = d->t2_valid;
	x->t2_corr = d->t2_corr;
	x->t2_max = d->t2_max;
	x->missed = d->missed;
	if (d->t2_valid && now > d->t2_at) {
		x->t2_age_ms = (uint32_t)((now - d->t2_at) / ONRP_PHY_TICKS_PER_MS);
	}
	for (unsigned int i = 0; i < ONRP_MAC_UL_QUEUE; i++) {
		x->queued += d->q[i].used;
	}
}

int mac_status_data_format(const struct onrp_mac_status *st, char *buf, size_t cap)
{
	const struct onrp_mac_data_stats *s = &st->stats.data;
	const struct onrp_mac_data_status *x = &st->data;
	size_t n = mac_fmt(buf, cap, 0,
			   "data: TBs sent %u (acked %u, NACKs %u, retx %u, lost %u), SDUs in %u "
			   "(dup %u), queued %u, HARQ responses %u, late %u, windows refused %u",
			   (unsigned int)s->tbs, (unsigned int)s->acked, (unsigned int)s->nacked,
			   (unsigned int)s->retx, (unsigned int)s->failed, (unsigned int)s->rx,
			   (unsigned int)s->dup, x->queued, (unsigned int)s->resp,
			   (unsigned int)s->late, (unsigned int)s->win_err);

	if (st->role == ONRP_MAC_ROLE_FT) {
		n += mac_fmt(buf, cap, n, ", keep-alives in %u, forgotten %u; T2 measured %u",
			     (unsigned int)s->keepalive, (unsigned int)s->forgotten,
			     (unsigned int)s->t2);
		if (x->t2_valid) {
			n += mac_fmt(buf, cap, n, ", last %d ticks (%d ns)", (int)x->t2_corr,
				     ns(x->t2_corr));
		}
		return (int)n;
	}
	n += mac_fmt(buf, cap, n,
		     ", missed %u (%u in a row), stuck %u, keep-alives %u; link HPC %s; T2 %s",
		     (unsigned int)s->miss, x->missed, (unsigned int)s->ul_stuck,
		     (unsigned int)s->keepalive,
		     x->link ? "set up" : "not yet", x->t2_only ? "only (no beacons)" : "+ beacons");
	if (x->t2_valid) {
		n += mac_fmt(buf, cap, n,
			     ", %u applied, grid error %d ticks (%d ns), max |%d| ticks, %u ms ago",
			     (unsigned int)s->t2, (int)x->t2_corr, ns(x->t2_corr), (int)x->t2_max,
			     (unsigned int)x->t2_age_ms);
	}
	return (int)n;
}

int mac_data_ind_format(const struct onrp_mac_ind *ind, char *buf, size_t cap)
{
	if (ind->type == ONRP_MAC_IND_DATA_TX) {
		const struct onrp_mac_data_tx *t = &ind->data_tx;

		return (int)mac_fmt(buf, cap, 0, "data %u to 0x%08x: %s after %u transmission(s)",
				    (unsigned int)t->handle, (unsigned int)t->peer_long_id,
				    t->delivered ? "delivered" : "given up", t->transmissions);
	}

	const struct onrp_mac_data_rx *r = &ind->data;
	size_t n = mac_fmt(buf, cap, 0, "data from 0x%08x (0x%04x), %u octets, RSSI %d dBm",
			   (unsigned int)r->peer_long_id, r->peer_short_id, r->len, r->rssi_2 / 2);

	if (r->sdu == NULL) {
		return (int)n; /* a copy without its octets (the node's event hook) */
	}
	n += mac_fmt(buf, cap, n, ": \"");
	/* The text as far as it is printable (shell tests send text). */
	for (uint16_t i = 0; i < r->len && n + 2U < cap; i++) {
		uint8_t c = r->sdu[i];

		n += mac_fmt(buf, cap, n, "%c", c >= 0x20 && c < 0x7F ? c : '.');
	}
	return (int)(n + mac_fmt(buf, cap, n, "\""));
}
