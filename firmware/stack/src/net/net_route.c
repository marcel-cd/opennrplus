// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: Selective Source Routing (TS 103 636-5 5.2.8.3,
 * 5.2.9; rule D1).
 *
 *  - A node registers (5.2.9.3): its MAC says when (mesh_sr.c: by its
 *    settings, no Source Routing IE); a Route Register IE with its
 *    parent's Long RD ID as the Source Routing ID behind an uplink
 *    routing header, as a DLC SDU of its own with repeats and a lifetime
 *    (net_fwdq.c, QoS signalling).
 *  - The sink collects them (5.2.9.2): node → its parent, newest wins;
 *    an entry lives two validity times (impl.: a node refreshes after
 *    one); a Route Error removes the next hop it names while that one's
 *    entry still goes through the router reporting it.
 *  - The path to a node, while mesh.source_routing is on: up its entries
 *    to the sink's own children; the first hop is the link, the others
 *    Next Hop Address IEs in order, the node last. The whole tree: there
 *    is no hop limit. An entry missing, a first hop no longer a child or
 *    a chain longer than the IEs hold: no path (the caller floods,
 *    5.2.8.3).
 *  - A child that registered through a router after the sink last heard it
 *    itself is not here any more, or never was: it left without a release
 *    that came, or it asked the sink for a better place and did not hear
 *    the answer (pt_try.c). By its entry then, not to the child (impl.):
 *    the MAC keeps it for keepalive.forget_after UL periods more, and what
 *    went there was lost.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "net_priv.h"

static uint32_t now_s(const struct onrp_mac *mac)
{
	return (uint32_t)(net_now_us(mac) / 1000000U);
}

static const struct onrp_net_reg *find(const struct onrp_net *n, const struct onrp_mac *mac,
				       uint32_t node)
{
	uint32_t life = 2U * mac->cfg.mesh.sr_validity_s;

	for (unsigned int i = 0; i < ONRP_NET_REG_MAX; i++) {
		const struct onrp_net_reg *e = &n->reg[i];

		if (e->node == node && node != 0U && now_s(mac) - e->at_s <= life) {
			return e;
		}
	}
	return NULL;
}

static void take(struct onrp_net *n, const struct onrp_mac *mac, uint32_t node, uint32_t via)
{
	struct onrp_net_reg *e = NULL;

	for (unsigned int i = 0; i < ONRP_NET_REG_MAX; i++) {
		struct onrp_net_reg *x = &n->reg[i];

		if (x->node == node || x->node == 0U) {
			e = x;
			break;
		}
		if (e == NULL || (int32_t)(x->at_s - e->at_s) < 0) {
			e = x; /* full: the oldest goes */
		}
	}
	*e = (struct onrp_net_reg){.node = node, .via = via, .at_s = now_s(mac)};
}

/* The child dst is with another parent by now. */
static bool elsewhere(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst)
{
	const struct onrp_net_reg *e = find(n, mac, dst);
	uint64_t silent_us = (uint64_t)onrp_mac_child_silent_ms(mac, dst) * 1000U;

	return e != NULL && e->via != n->long_id &&
	       e->at_s >= (uint32_t)((net_now_us(mac) - silent_us) / 1000000U);
}

int net_route_rx(struct onrp_net *n, struct onrp_mac *mac, const uint8_t *pdu, size_t len)
{
	struct onrp_dlc_pdu p;
	struct onrp_dlc_ext x;

	if (onrp_dlc_pdu_decode(pdu, len, &p) != 0 || !p.ext ||
	    onrp_dlc_ext_decode(p.sdu, p.sdu_len, &x) != 0 || x.kind == ONRP_DLC_EXT_CVG) {
		return -ENOENT;
	}
	if (x.kind == ONRP_DLC_EXT_ROUTE_REG) {
		take(n, mac, x.route.src, x.sr_id);
		n->stats.reg_in++;
		if (onrp_mac_child_is(mac, x.route.src) && elsewhere(n, mac, x.route.src)) {
			/* Sent to it here just before: the link would wait for
			 * its answer, and all behind it. */
			net_mac_recall(n, mac, x.route.src);
		}
		return 0;
	}
	n->stats.route_err++;
	for (unsigned int i = 0; i < ONRP_NET_REG_MAX; i++) {
		/* Only an entry still through the router that reports it: one
		 * that moved may have registered anew meanwhile (simulator,
		 * a router's move). */
		if (n->reg[i].node == x.err_addr && n->reg[i].via == x.route.src) {
			n->reg[i] = (struct onrp_net_reg){0}; /* where it was is gone */
		}
	}
	return 0;
}

bool net_route_path(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst,
		    uint32_t *first, uint32_t *hops, uint8_t *n_hops)
{
	uint32_t chain[ONRP_DLC_NEXT_HOPS_MAX + 1U];
	uint8_t depth = 1;

	*n_hops = 0;
	chain[0] = dst;
	if (onrp_mac_child_is(mac, dst) &&
	    (mac->cfg.mesh.source_routing == 0U || !elsewhere(n, mac, dst))) {
		*first = dst;
		return true;
	}
	if (mac->cfg.mesh.source_routing == 0U) {
		return false;
	}
	for (;;) {
		const struct onrp_net_reg *e = find(n, mac, chain[depth - 1U]);

		if (e == NULL || depth > ONRP_DLC_NEXT_HOPS_MAX) {
			return false;
		}
		if (e->via == n->long_id) {
			break;
		}
		chain[depth++] = e->via;
	}
	if (!onrp_mac_child_is(mac, chain[depth - 1U])) {
		return false; /* an old entry: its first hop left */
	}
	*first = chain[depth - 1U];
	for (int i = (int)depth - 2; i >= 0; i--) {
		hops[(*n_hops)++] = chain[i];
	}
	return true;
}

bool onrp_net_reaches(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst)
{
	uint32_t first, hops[ONRP_DLC_NEXT_HOPS_MAX];
	uint8_t n_hops;

	return n != NULL && mac != NULL && net_route_path(n, mac, dst, &first, hops, &n_hops);
}

void onrp_net_on_mac_sr(struct onrp_net *n, struct onrp_mac *mac,
			const struct onrp_mac_sr_ind *ind)
{
	uint8_t buf[32];
	struct onrp_dlc_ext x = {.kind = ONRP_DLC_EXT_ROUTE_REG};
	int len;

	if (n == NULL || mac == NULL || ind == NULL || n->sink ||
	    net_route_for(n, NET_LONG_ID_BACKEND, ONRP_CVG_EP_COJP, &x.route) != 0) {
		return; /* COJP: QoS signalling (net.c) */
	}
	x.sr_id = ind->id;
	len = onrp_dlc_ext_encode(&x, buf, sizeof(buf));
	if (len > 0 && net_fwd_put(n, mac, 0U, buf, (size_t)len, true, net_now_us(mac)) == 0) {
		n->stats.reg_out++;
	}
}
