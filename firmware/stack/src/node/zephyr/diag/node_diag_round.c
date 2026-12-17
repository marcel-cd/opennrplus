// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * One round of the node's diagnostics (node_own_priv.h): the
 * sections, then only what changed — the payload costs airtime: one
 * transport block carries 180 octets of it at MCS3 with 4-subslot parts
 * (doc/stack/dlc.org).
 *
 *  - Full every FULL_EVERY rounds (the first too), after a round not sent
 *    and when a counter went down (the MAC started again): every section,
 *    the counters as totals.
 *  - Else sync always; mac and system when they changed; the counters as
 *    the rise since the last round sent, left out when none rose.
 *  - Packed: as many sections into one Envelope as fit a short message
 *    (ONRP_NET_SDU_SHORT, a round stays a few transport blocks).
 *  - A router: its cell (cell, as mac), then every round one child per
 *    child of its cell, each in an Envelope of its own (a Report carries
 *    one), as the gateway radio sends its children.
 * On a node the moving values are in sync, not in mac and system.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <pb_encode.h>

#include <onrp/cvg/ep.h>
#include <onrp/diag_pb.h>
#include <onrp/node_adv.h>
#include <onrp/node_join.h>

#include "mesh-messages_001.pb.h"
#include "node_own_priv.h"

LOG_MODULE_DECLARE(onrp_diag, CONFIG_ONRP_NODE_LOG_LEVEL);

#define FULL_EVERY 10U

/* The order they are packed in. */
enum { S_SYNC, S_MAC, S_SYSTEM, S_MAC_STATS, S_DATA, S_NET, S_CELL, S_N };

/* The counter messages are uint32 fields only: risen field by field. */
BUILD_ASSERT(sizeof(onrp_diag_MacStats) % sizeof(uint32_t) == 0);
BUILD_ASSERT(sizeof(onrp_diag_DataStats) % sizeof(uint32_t) == 0);
BUILD_ASSERT(sizeof(onrp_diag_NetStats) % sizeof(uint32_t) == 0);

/* The diagnostics thread's. */
static struct {
	onrp_diag_Sync sync;
	onrp_diag_MacState mac, mac_sent;
	onrp_diag_MacState cell, cell_sent; /* a router's FT */
	bool routes;
	onrp_diag_System sys, sys_sent;
	onrp_diag_MacStats ms, ms_prev, ms_out;
	onrp_diag_DataStats ds, ds_prev, ds_out;
	onrp_diag_NetStats ns, ns_prev, ns_out;
	bool have_prev;
} r;

static struct onrp_diag_sec sec[S_N];
static const struct onrp_diag_sec *child; /* a Report's child section, or NULL */
static bool on[S_N];
static onrp_mesh_Envelope env;
static uint8_t buf[ONRP_NET_SDU_SHORT];

void node_diag_round_reset(void)
{
	r.have_prev = false;
}

/* out = now - before; -1 if one went down, else whether one rose. */
static int rise(void *out, const void *now, const void *before, size_t size)
{
	uint32_t *o = out;
	const uint32_t *a = now, *b = before;
	bool any = false;

	for (size_t i = 0; i < size / sizeof(uint32_t); i++) {
		if (a[i] < b[i]) {
			return -1;
		}
		o[i] = a[i] - b[i];
		any = any || o[i] != 0U;
	}
	return any ? 1 : 0;
}

static void collect(const struct onrp_mac_status *st)
{
	static struct onrp_net_stats ns;
	struct onrp_node *n = node_own_node();
	onrp_diag_MacState *m = &r.mac;
	onrp_diag_Sync *y = &r.sync;

	memset(&r.mac, 0, sizeof(r.mac));
	memset(&r.sync, 0, sizeof(r.sync));
	memset(&r.sys, 0, sizeof(r.sys));
	onrp_diag_mac_state(m, st);
	node_diag_mac_extra(m);
	/* The moving values to sync, out of mac. */
	y->rssi_2 = m->rssi_2;
	y->drift_ppb = m->drift_ppb;
	y->t2_corr = m->t2_corr;
	y->t2_max = m->t2_max;
	y->t2_age_ms = m->t2_age_ms;
	y->cw = m->cw;
	y->hold_ms = m->hold_ms;
	y->queued = m->queued;
	y->data_missed = m->data_missed;
	y->route_cost = m->route_cost;
	y->candidates = m->candidates;
	m->rssi_2 = m->drift_ppb = m->t2_corr = m->t2_max = 0;
	m->t2_age_ms = m->cw = m->hold_ms = m->queued = m->data_missed = 0;
	m->route_cost = m->candidates = m->frame = 0;
	m->alloc.next_sfn = 0;
	node_diag_system(&r.sys, y);
	/* A router: its cell, without what moves. */
	static struct onrp_mac_status ft;

	memset(&r.cell, 0, sizeof(r.cell));
	r.routes = node_diag_cell(&ft, 0, NULL) == 0;
	if (r.routes) {
		onrp_diag_mac_state(&r.cell, &ft);
		r.cell.frame = 0;
	}
	memset(&r.ms, 0, sizeof(r.ms));
	memset(&r.ds, 0, sizeof(r.ds));
	memset(&r.ns, 0, sizeof(r.ns));
	onrp_diag_mac_stats(&r.ms, &st->stats);
	onrp_diag_data_stats(&r.ds, &st->stats.data);
	onrp_node_lock(n);
	ns = onrp_node_net(n)->stats;
	onrp_node_unlock(n);
	onrp_diag_net_stats(&r.ns, &ns);
}

/* What goes this round; whether it is a full one. */
static bool choose(uint32_t seq)
{
	int a = 0, b = 0, c = 0;
	bool full = !r.have_prev || (seq - 1U) % FULL_EVERY == 0U;

	if (!full) {
		a = rise(&r.ms_out, &r.ms, &r.ms_prev, sizeof(r.ms));
		b = rise(&r.ds_out, &r.ds, &r.ds_prev, sizeof(r.ds));
		c = rise(&r.ns_out, &r.ns, &r.ns_prev, sizeof(r.ns));
		full = a < 0 || b < 0 || c < 0;
	}
	sec[S_SYNC] = (struct onrp_diag_sec){onrp_diag_Sync_fields, &r.sync};
	sec[S_MAC] = (struct onrp_diag_sec){onrp_diag_MacState_fields, &r.mac};
	sec[S_SYSTEM] = (struct onrp_diag_sec){onrp_diag_System_fields, &r.sys};
	sec[S_MAC_STATS] = (struct onrp_diag_sec){onrp_diag_MacStats_fields, full ? &r.ms : &r.ms_out};
	sec[S_DATA] = (struct onrp_diag_sec){onrp_diag_DataStats_fields, full ? &r.ds : &r.ds_out};
	sec[S_NET] = (struct onrp_diag_sec){onrp_diag_NetStats_fields, full ? &r.ns : &r.ns_out};
	sec[S_CELL] = (struct onrp_diag_sec){onrp_diag_MacState_fields, &r.cell};
	on[S_SYNC] = true;
	on[S_MAC] = full || memcmp(&r.mac, &r.mac_sent, sizeof(r.mac)) != 0;
	on[S_SYSTEM] = full || memcmp(&r.sys, &r.sys_sent, sizeof(r.sys)) != 0;
	on[S_MAC_STATS] = full || a > 0;
	on[S_DATA] = full || b > 0;
	on[S_NET] = full || c > 0;
	on[S_CELL] = r.routes && (full || memcmp(&r.cell, &r.cell_sent, sizeof(r.cell)) != 0);
	return full;
}

/* The Envelope with the sections in `mask`. */
static void envelope(uint32_t seq, bool full, uint32_t mask)
{
	onrp_diag_Report *rep = &env.payload.onrp_diag;
	pb_callback_t *cb[S_N] = {&rep->sync,	   &rep->mac,  &rep->system, &rep->mac_stats,
				  &rep->data, &rep->net, &rep->cell};

	memset(&env, 0, sizeof(env));
	env.which_payload = onrp_mesh_Envelope_onrp_diag_tag;
	rep->seq = seq;
	rep->full = full;
	for (unsigned int k = 0; k < S_N; k++) {
		onrp_diag_sec_set(cb[k], (mask & BIT(k)) != 0U ? &sec[k] : NULL);
	}
	onrp_diag_sec_set(&rep->child, child);
}

static int send(uint32_t seq, bool full, uint32_t mask, int64_t deadline, size_t *octets)
{
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));
	int h;

	envelope(seq, full, mask);
	if (!pb_encode(&out, onrp_mesh_Envelope_fields, &env)) {
		return -EMSGSIZE;
	}
	*octets += out.bytes_written;
	for (;;) {
		h = onrp_node_own_send(node_own_node(), ONRP_CVG_EP_ENVELOPE, ONRP_NODE_QOS_0, buf,
				       out.bytes_written);
		if (h != -ENOBUFS || k_uptime_get() >= deadline) {
			return h < 0 ? h : 0;
		}
		k_sleep(K_MSEC(500));
	}
}

/* The sections that are on, as few Envelopes as fit. */
static int pack(uint32_t seq, bool full, int64_t deadline, unsigned int *msgs, size_t *octets)
{
	uint32_t mask = 0;
	size_t size;
	int err;

	for (unsigned int k = 0; k < S_N; k++) {
		if (!on[k]) {
			continue;
		}
		envelope(seq, full, mask | BIT(k));
		if (mask != 0U && (!pb_get_encoded_size(&size, onrp_mesh_Envelope_fields, &env) ||
				   size > sizeof(buf))) {
			err = send(seq, full, mask, deadline, octets);
			if (err) {
				return err;
			}
			(*msgs)++;
			mask = 0;
		}
		mask |= BIT(k);
	}
	err = send(seq, full, mask, deadline, octets);
	*msgs += err == 0;
	return err;
}

/* A router's children, one Envelope each (the stack's child info of its
 * FT; the cloud shows their link). */
static int children(uint32_t seq, bool full, int64_t deadline, unsigned int *msgs,
		    size_t *octets)
{
	static struct onrp_mac_child_info ci;
	static onrp_diag_Child c;
	const struct onrp_diag_sec cs = {onrp_diag_Child_fields, &c};
	int err = 0;

	for (unsigned int i = 0; err == 0 && node_diag_cell(NULL, i, &ci) == 0; i++) {
		memset(&c, 0, sizeof(c));
		onrp_diag_child(&c, &ci);
		child = &cs;
		err = send(seq, full, 0, deadline, octets);
		child = NULL;
		*msgs += err == 0;
	}
	return err;
}

int node_diag_round(uint32_t seq, uint32_t interval_s)
{
	static struct onrp_mac_status st;
	int64_t deadline = k_uptime_get() + (int64_t)interval_s * 500;
	unsigned int msgs = 0;
	size_t octets = 0;
	bool full;
	int err;

	struct onrp_node_join_info ji;

	onrp_node_join_info(node_own_node(), &ji);
	if (!ji.joined || node_diag_pt_status(&st) != 0) {
		LOG_INF("diagnostics round %u: no network", seq);
		return -EAGAIN;
	}
	collect(&st);
	full = choose(seq);
	err = pack(seq, full, deadline, &msgs, &octets);
	if (err == 0 && r.routes) {
		err = children(seq, full, deadline, &msgs, &octets);
	}
	if (err) {
		r.have_prev = false; /* the next round full */
		LOG_WRN("diagnostics round %u cut (%d)", seq, err);
		return err;
	}
	r.mac_sent = r.mac;
	r.cell_sent = r.cell;
	r.sys_sent = r.sys;
	r.ms_prev = r.ms;
	r.ds_prev = r.ds;
	r.ns_prev = r.ns;
	r.have_prev = true;
	LOG_INF("diagnostics round %u%s: %u message(s), %u octets", seq, full ? " (full)" : "",
		msgs, (unsigned int)octets);
	return 0;
}
