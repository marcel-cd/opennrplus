// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: the status snapshot and the text of states, indications and
 * the status, the same on every shell (Zephyr logs, simulator). Plain C,
 * no 64-bit printf conversions (not every libc has them): times are
 * printed in µs modulo 2^32.
 */

#include <errno.h>
#include <stdio.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

const char *onrp_mac_state_str(uint8_t state)
{
	static const char *const names[] = {"idle", "scan", "beacon", "search", "acquire",
					    "synced"};

	return state < sizeof(names) / sizeof(names[0]) ? names[state] : "?";
}

int onrp_mac_status_get(const struct onrp_mac *mac, struct onrp_mac_status *st)
{
	if (mac == NULL || mac->env == NULL || st == NULL) {
		return -EINVAL;
	}

	const struct onrp_mac_pt_state *pt = mac->pt;
	bool synced = mac->state == ONRP_MAC_STATE_SYNCED || mac->state == ONRP_MAC_STATE_ACQUIRE;

	*st = (struct onrp_mac_status){
		.role = mac->role,
		.state = mac->state,
		.long_id = mac->long_id,
		.short_id = onrp_phy_short_id(mac->env->phy),
		.mcs = mac->par.mcs,
		.sig_mcs = mac_sig_mcs(mac),
		.stats = mac->stats,
	};
	if (MAC_FT(mac)) {
		st->carrier = mac->state == ONRP_MAC_STATE_BEACON ? mac->ft->carrier : 0;
		st->frame = mac->ft->next_cb < mac->ft->next_nb ? mac->ft->next_cb : mac->ft->next_nb;
		st->frame0 = mac->ft->frame0;
		st->scan_valid = mac->ft->scanned && mac_now(mac) < mac->ft->scan_valid_until;
		st->join_left_s = onrp_mac_join_left_s(mac);
		mac_status_assoc(mac, st);
		mac_status_data(mac, st);
		return 0;
	}
	mac_status_assoc(mac, st);
	mac_status_data(mac, st);
	st->candidates = pt->n_cand;
	if (pt->as.state == ONRP_MAC_ASSOC_DONE) {
		st->link = pt->lk; /* as the FT gave it */
		st->link_mcs = mac_pt_link_mcs(mac);
		st->link_cqi = pt->d.la.peer_cqi;
	}
	if (synced) {
		st->carrier = pt->ft.carrier;
		st->ft_long_id = pt->ft.long_id;
		st->ft_short_id = pt->ft.short_id;
		st->anchor = pt->base;
		st->anchor_sfn = pt->base_sfn;
		st->drift_ppb = pt->drift_ppb;
		st->drift_valid = pt->drift_valid;
		st->rssi_2 = pt->ft.rssi_2;
		st->route_cost = pt->ft.route_cost;
		st->route_sink = pt->ft.route_sink;
		st->app_seq = pt->ft.app_seq;
		st->link_cost = pt->as.state == ONRP_MAC_ASSOC_DONE ? mac_pt_link_cost(mac) : 0U;
	}
	return 0;
}

static const char *kind_str(uint8_t kind)
{
	return kind == ONRP_MAC_BEACON_CLUSTER ? "Cluster" : "Network";
}

/* 0.5 dBm steps as "-58.5". */
static void q1_str(int16_t q1, char out[12])
{
	int v = q1 < 0 ? -q1 : q1;

	(void)snprintf(out, 12, "%s%d.%d", q1 < 0 ? "-" : "", v / 2, (v % 2) * 5);
}

static uint32_t us32(uint64_t ticks)
{
	return (uint32_t)ONRP_PHY_TICKS_TO_US(ticks);
}

int onrp_mac_ind_format(const struct onrp_mac_ind *ind, char *buf, size_t cap)
{
	char r[12];

	switch (ind->type) {
	case ONRP_MAC_IND_RX_PDU:
		return snprintf(buf, cap, "PDU header type %u from short 0x%04x, %u octets",
				ind->rx.hdr.type, ind->rx.tx_short_id, ind->rx.len);
	case ONRP_MAC_IND_TX_DONE:
		return snprintf(buf, cap, "%s Beacon frame %u (SFN %u): %s", kind_str(ind->tx.kind),
				(unsigned int)ind->tx.frame, (unsigned int)(ind->tx.frame & 0xFFU),
				onrp_phy_result_str(ind->tx.result));
	case ONRP_MAC_IND_CHANNEL:
		if (ind->channel.moved) {
			return snprintf(buf, cap, "cluster channel %u now, changed from %u without a break",
					ind->channel.carrier, ind->channel.was);
		}
		if (!ind->channel.scanned) {
			return snprintf(buf, cap, "cluster channel %u (radio.channel)",
					ind->channel.carrier);
		}
		return snprintf(buf, cap,
				"cluster channel %u by scan of %u channels: free %u possible %u busy %u",
				ind->channel.carrier, ind->channel.channels, ind->channel.free,
				ind->channel.possible, ind->channel.busy);
	case ONRP_MAC_IND_BEACON: {
		const struct onrp_mac_beacon_rx *b = &ind->beacon;

		q1_str(b->rssi_2, r);
		if (b->kind == ONRP_MAC_BEACON_CLUSTER) {
			return snprintf(buf, cap,
					"Cluster Beacon from FT 0x%08x (0x%04x) ch %u SFN %u, RSSI %s dBm, cost %u",
					(unsigned int)b->ft_long_id, b->ft_short_id, b->carrier, b->sfn, r,
					b->route_cost);
		}
		return snprintf(buf, cap,
				"Network Beacon from FT 0x%08x (0x%04x) ch %u, RSSI %s dBm, next CB in %u us on %u",
				(unsigned int)b->ft_long_id, b->ft_short_id, b->carrier, r,
				(unsigned int)b->time_to_next_us, b->next_channel);
	}
	case ONRP_MAC_IND_SYNC: {
		const struct onrp_mac_sync *s = &ind->sync;

		if (s->event == ONRP_MAC_SYNC_LOST) {
			return snprintf(buf, cap, "sync lost: FT 0x%08x on channel %u, %u beacons missed",
					(unsigned int)s->ft_long_id, s->carrier, s->missed);
		}
		q1_str(s->rssi_2, r);
		return snprintf(buf, cap,
				"%s FT 0x%08x on channel %u, SFN %u at %u us, offset %d ticks (%d ns), "
				"drift %d ppb%s, RSSI %s dBm",
				s->event == ONRP_MAC_SYNC_LOCKED ? "synced to" : "tracking",
				(unsigned int)s->ft_long_id, s->carrier, s->sfn,
				(unsigned int)us32(s->frame_start), (int)s->offset,
				(int)((int64_t)s->offset * 1000000 / 69120), (int)s->drift_ppb,
				s->drift_valid ? "" : " (not yet)", r);
	}
	case ONRP_MAC_IND_ASSOC:
		return mac_assoc_ind_format(&ind->assoc, buf, cap);
	case ONRP_MAC_IND_DATA:
	case ONRP_MAC_IND_DATA_TX:
		return mac_data_ind_format(ind, buf, cap);
	case ONRP_MAC_IND_ROUTE:
		return snprintf(buf, cap, "parent 0x%08x: %s", (unsigned int)ind->route.parent_long_id,
				ind->route.route ? "route (E1)" : "routing ends");
	case ONRP_MAC_IND_SOURCE_ROUTING:
		return snprintf(buf, cap, "Route Register to sink 0x%08x: parent 0x%08x%s",
				(unsigned int)ind->sr.sink, (unsigned int)ind->sr.id,
				ind->sr.refresh ? ", validity over" : "");
	case ONRP_MAC_IND_WAKE:
		return snprintf(buf, cap, "wake-up for the data service");
	case ONRP_MAC_IND_WIN_TX:
		return snprintf(buf, cap, "broadcast window: #%u %s, room for %u",
				(unsigned int)ind->win_tx.handle,
				ind->win_tx.sent ? "sent" : "dropped", ind->win_tx.room);
	default:
		return snprintf(buf, cap, "indication %d", (int)ind->type);
	}
}

int onrp_mac_status_format(const struct onrp_mac_status *st, char *buf, size_t cap)
{
	const struct onrp_mac_stats *x = &st->stats;
	char r[12];
	size_t n = 0;

	if (st->role == ONRP_MAC_ROLE_FT) {
		n += mac_fmt(buf, cap, n,
			     "FT 0x%08x (0x%04x) %s, channel %u, next beacon frame %u, scan %s\n",
			     (unsigned int)st->long_id, st->short_id, onrp_mac_state_str(st->state),
			     st->carrier, (unsigned int)st->frame,
			     st->scan_valid ? "valid" : "not valid");
		n += mac_fmt(buf, cap, n,
			     "beacons %u (on the beacon channel %u, busy %u), TX errors %u, late %u "
			     "(beacons %u, doors %u, the rest channel measurements), scans %u "
			     "(left out %u)\n",
			     (unsigned int)x->tx, (unsigned int)x->nbc, (unsigned int)x->nbc_busy,
			     (unsigned int)x->tx_err, (unsigned int)x->late,
			     (unsigned int)x->late_beacon, (unsigned int)x->late_door,
			     (unsigned int)x->scans, (unsigned int)x->scan_skip);
	} else {
		q1_str(st->rssi_2, r);
		n += mac_fmt(buf, cap, n,
			     "PT 0x%08x (0x%04x) %s, FT 0x%08x on channel %u, SFN %u, drift %d ppb, "
			     "RSSI %s dBm, cost %u, link %u, uplink MCS%u of %u (its CQI %u)\n",
			     (unsigned int)st->long_id, st->short_id, onrp_mac_state_str(st->state),
			     (unsigned int)st->ft_long_id, st->carrier, st->anchor_sfn,
			     (int)st->drift_ppb, r, st->route_cost, st->link_cost, st->link_mcs,
			     st->mcs, st->link_cqi);
		n += mac_fmt(buf, cap, n,
			     "beacons %u, missed %u, syncs %u, lost %u, FTs in last pass %u, "
			     "RX errors %u\n",
			     (unsigned int)x->beacons, (unsigned int)x->missed, (unsigned int)x->syncs,
			     (unsigned int)x->lost, st->candidates, (unsigned int)x->rx_err);
	}
	n += (size_t)mac_status_assoc_format(st, buf + ONRP_MIN(n, cap), cap > n ? cap - n : 0);
	n += mac_fmt(buf, cap, n, "\n");
	return (int)(n + (size_t)mac_status_data_format(st, buf + ONRP_MIN(n, cap),
							  cap > n ? cap - n : 0));
}
