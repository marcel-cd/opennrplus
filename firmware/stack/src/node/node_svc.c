// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: its CDD entity and its update entity (<onrp/cdd.h>,
 * <onrp/ota.h>; doc/stack/cdd.org, doc/stack/update.org; rules C1, O1) on
 * its instances and its data service. In the radio's context with the
 * environment's lock held, as every indication.
 *
 *  - Their messages go hop by hop (routing type 101, <onrp/net.h>): to
 *    the parent over the PT, to a child over the FT. What comes on their
 *    endpoints is theirs, never the app's.
 *  - CDD hears the parent's number in the answers to the PT's uplinks
 *    and gives the FT its own for its answers (never a beacon: rule C1);
 *    a new or changed item goes to its entity (the update's control)
 *    and to the app (the cdd hook).
 *  - The update's airtime: the FT gives a child it serves its
 *    transfer slot (onrp_mac_xfer_open(), doc/stack/mac.org).
 *  - After every indication both run what is due; the MAC's one wake-up
 *    is the earliest of theirs and the data service's QoS 1 (node_ind.c).
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg/ep.h>
#include <onrp/node.h>

#include "node_priv.h"

static struct onrp_mac *clock_of(const struct onrp_node *n)
{
	return n->pt != NULL ? n->pt : n->ft;
}

uint64_t node_ms(const struct onrp_node *n)
{
	const struct onrp_mac *m = clock_of(n);

	return m != NULL && m->env != NULL ? m->env->now(m->env->ctx) / ONRP_PHY_TICKS_PER_MS : 0U;
}

/* The PT's parent (0: none). */
static uint32_t parent(const struct onrp_node *n)
{
	return n->linked ? n->parent_id : 0U;
}

/* The instance a neighbour is reached through: its parent, or a child. */
static struct onrp_mac *via(struct onrp_node *n, uint32_t peer)
{
	if (peer != 0U && peer == parent(n)) {
		return n->pt;
	}
	return node_on(n->ft) && onrp_mac_child_is(n->ft, peer) &&
			       !onrp_mac_link_pledge(n->ft, peer)
		       ? n->ft
		       : NULL;
}

int node_svc_send(struct onrp_node *n, uint32_t peer, uint16_t ep, const uint8_t *pdu, size_t len)
{
	struct onrp_mac *m = n->pledge ? NULL : via(n, peer);

	return m != NULL ? onrp_net_send(&n->net, m, peer, ep, pdu, len) : -EAGAIN;
}

int node_svc_children(struct onrp_node *n, uint32_t *ids, int max)
{
	struct onrp_mac_child_info c;
	int k = 0;

	if (!node_on(n->ft)) {
		return -ENODEV;
	}
	for (unsigned int i = 0; k < max && onrp_mac_child_get(n->ft, i, &c) == 0; i++) {
		if (!onrp_mac_link_pledge(n->ft, c.long_id)) {
			ids[k++] = c.long_id; /* a pledge's link carries the join only (J1) */
		}
	}
	return k;
}

/* ---- CDD's port --------------------------------------------------------------------- */

static int cdd_send(void *ctx, uint32_t peer, uint16_t ep, const uint8_t *pdu, size_t len)
{
	struct onrp_node *n = ctx;
	struct onrp_mac *m = n->pledge ? NULL : via(n, peer);

	/* -5 C.2.3.1: the latest content — a child that asks again while the
	 * answer waits (one that listens seldom) gets that one, renewed, not
	 * one more behind it. */
	return m != NULL ? onrp_net_send_latest(&n->net, m, peer, ep, pdu, len) : -EAGAIN;
}

/* The content sent as handle still waits to go (the CDD's port). */
static bool cdd_pending(void *ctx, int handle)
{
	return onrp_net_pending(&((struct onrp_node *)ctx)->net, handle);
}

static void cdd_announce(void *ctx, uint8_t seq)
{
	struct onrp_node *n = ctx;

	if (n->ft != NULL) {
		(void)onrp_mac_app_seq_set(n->ft, seq); /* by unicast only (C1) */
	}
}

static void cdd_item(void *ctx, uint16_t ep, const uint8_t *data, size_t len)
{
	struct onrp_node *n = ctx;
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_CDD};
	struct onrp_ota_ctl c;
	size_t used;

	if (ep == ONRP_CVG_EP_OTA) {
		/* TS 103 874-4 Annex A: the first OTA Control Element. */
		bool ok = data != NULL && onrp_ota_ctl_decode(data, len, &c, &used) == 0;

		onrp_ota_control(&n->ota, ok ? &c : NULL, node_ms(n));
	}
	e.msg = (struct onrp_node_msg){.endpoint = ep, .from = ONRP_NODE_BACKEND, .data = data,
				       .len = data != NULL ? len : 0U};
	node_post(n, &e);
}

static int cdd_children(void *ctx, uint32_t *ids, int max)
{
	int k = node_svc_children(ctx, ids, max);

	return k < 0 ? 0 : k;
}

/* ---- The update's port -------------------------------------------------------------- */

static int ota_send(void *ctx, uint32_t peer, const uint8_t *msg, size_t len)
{
	return node_svc_send(ctx, peer, ONRP_CVG_EP_OTA, msg, len);
}

static size_t ota_room(void *ctx, uint32_t peer)
{
	struct onrp_node *n = ctx;
	struct onrp_mac *m = via(n, peer);

	return m != NULL ? onrp_net_send_one_max(&n->net, m, peer, ONRP_CVG_EP_OTA) : 0U;
}

static int ota_airtime(void *ctx, uint32_t child, bool on)
{
	struct onrp_node *n = ctx;

	if (n->ft == NULL) {
		return -ENODEV;
	}
	return on ? onrp_mac_xfer_open(n->ft, child) : onrp_mac_xfer_close(n->ft, child);
}

static int ota_children(void *ctx, uint32_t *ids, int max)
{
	return node_svc_children(ctx, ids, ids != NULL ? max : 0);
}

/* The MAC builds the child's next transfer TB: a Block Transfer
 * as one complete DLC PDU, written in place (<onrp/net.h> net_one.c). */
static int ota_fill(void *ctx, uint32_t child, uint8_t *sdu, size_t cap)
{
	struct onrp_node *n = ctx;
	size_t h = onrp_net_one_head(&n->net, child, ONRP_CVG_EP_OTA);
	int k;

	if (h == 0U || cap <= h) {
		return 0;
	}
	k = onrp_ota_fill(&n->ota, child, &sdu[h], cap - h, node_ms(n));
	if (k <= 0) {
		return 0;
	}
	k = onrp_net_one_finish(&n->net, child, ONRP_CVG_EP_OTA, sdu, cap, (size_t)k);
	return k > 0 ? k : 0;
}

void node_svc_xfer(struct onrp_node *n, struct onrp_mac *ft)
{
	(void)onrp_mac_xfer_buf_set(ft, n->xtb, ONRP_MAC_XFER_TB_MAX);
	(void)onrp_mac_xfer_fill_set(ft, ota_fill, n);
}

static void ota_event(void *ctx, const struct onrp_ota_evt *ev)
{
	const struct onrp_node_evt e = {.type = ONRP_NODE_EVT_UPDATE, .update = *ev};

	node_post(ctx, &e);
}

static uint32_t ota_random(void *ctx)
{
	const struct onrp_mac *m = clock_of(ctx);

	return m != NULL && m->env != NULL ? m->env->random(m->env->ctx) : 0U;
}

/* ---- Set up, indications, time ------------------------------------------------------ */

void node_svc_init(struct onrp_node *n)
{
	const struct onrp_cdd_port cp = {.send = cdd_send, .announce = cdd_announce,
					 .item = cdd_item, .children = cdd_children,
					 .pending = cdd_pending, .ctx = n};

	const struct onrp_mac *m = clock_of(n);

	onrp_cdd_init(&n->cdd, n->cfg.long_id, n->cfg.role == ONRP_NODE_ROLE_SINK, &cp);
	if (n->cfg.role == ONRP_NODE_ROLE_SINK && m != NULL && m->env != NULL) {
		/* The sink's data is numbered from a random number on: after a
		 * restart the data it is given again gets another number than
		 * the nodes hold, and they fetch it (impl.; a host that keeps
		 * the number gives it: onrp_node_cdd_seq_set()). */
		onrp_cdd_seq_set(&n->cdd, (uint8_t)(m->env->random(m->env->ctx) % 255U + 1U));
	}
	node_all_reset(n);
	node_peer_reset(n);
}

void node_svc_update_init(struct onrp_node *n)
{
	struct onrp_ota_cfg c = {.hw_model = n->cfg.hw_model, .can_route = n->cfg.may_route};
	struct onrp_ota_port op = {.send = ota_send, .room = ota_room, .airtime = ota_airtime,
				   .children = ota_children, .event = ota_event,
				   .random = ota_random, .ctx = n};

	if (n->cfg.product_uuid != NULL) {
		memcpy(c.vendor, n->cfg.product_uuid, sizeof(c.vendor));
	}
	if (n->cfg.running_version != NULL) {
		c.has_runs = true;
		c.runs = *n->cfg.running_version;
	}
	node_pass_port(&op); /* several children at once (node_pass.c) */
	onrp_ota_init(&n->ota, &c, &op);
	if (n->cfg.update_store != NULL) {
		onrp_ota_store_set(&n->ota, n->cfg.update_store);
	}
}

bool node_svc_data(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_net_rx *rx)
{
	uint64_t now = node_ms(n);

	if (rx->ep == ONRP_CVG_EP_CDD_REQ || rx->ep == ONRP_CVG_EP_CDD_RESP) {
		onrp_cdd_rx(&n->cdd, rx->src, rx->ep, rx->data, rx->len, now);
		return true;
	}
	if (rx->ep == ONRP_CVG_EP_OTA) {
		onrp_ota_rx(&n->ota, rx->src, mac == n->ft, rx->data, rx->len, now);
		return true;
	}
	if (rx->ep == ONRP_CVG_EP_ALL) {
		node_all_rx(n, mac, rx);
		return true;
	}
	if (rx->ep == ONRP_CVG_EP_PEER || rx->ep == ONRP_CVG_EP_PEER_Q1) {
		node_peer_rx(n, mac, rx);
		return true;
	}
	return false;
}

void node_svc_ind(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_mac_ind *ind)
{
	uint64_t now = node_ms(n);
	struct onrp_mac_status st;

	if (ind->type == ONRP_MAC_IND_ASSOC && mac == n->pt) {
		uint32_t p = ind->assoc.event == ONRP_MAC_ASSOC_ACCEPTED ? ind->assoc.peer_long_id
									  : 0U;

		n->parent_id = p;

		if (p != 0U && !n->pledge && onrp_mac_status_get(mac, &st) == 0) {
			/* Its number is not known yet (0): the content comes
			 * unasked (C.2.3.1), the number in its answers. */
			onrp_cdd_parent(&n->cdd, p, st.route_sink, st.app_seq, now);
		} else if (p == 0U) {
			onrp_cdd_parent(&n->cdd, 0, 0, 0, now);
		}
		onrp_ota_parent(&n->ota, p, now);
	} else if (ind->type == ONRP_MAC_IND_ASSOC && mac == n->ft &&
		   ind->assoc.event != ONRP_MAC_ASSOC_REJECTED) {
		bool came = ind->assoc.event == ONRP_MAC_ASSOC_ACCEPTED;

		if (!came) {
			onrp_cdd_child_gone(&n->cdd, ind->assoc.peer_long_id);
		} else {
			onrp_cdd_child_came(&n->cdd, ind->assoc.peer_long_id);
		}
		onrp_ota_child(&n->ota, ind->assoc.peer_long_id, came, now);
		node_all_child(n, ind->assoc.peer_long_id, came);
	}
}

uint64_t node_svc_poll(struct onrp_node *n)
{
	uint64_t now = node_ms(n), a, b, c;

	if (n->svc_busy || !n->attached) {
		return 0;
	}
	n->svc_busy = true;
	/* An FT that started (a router appointed, a restart) announces. */
	if (n->ft != NULL && onrp_mac_app_seq(n->ft) !=
				     (n->cdd.cdc.valid ? n->cdd.cdc.seq : ONRP_CDD_SEQ_NONE)) {
		onrp_cdd_ft_started(&n->cdd);
	}
	/* A member learns its parent's CDD number from the answers to its
	 * uplinks, never from a beacon (C1): told to the CDD here (C.2.1.2). */
	if (n->pt != NULL && n->linked && !n->pledge) {
		uint32_t sink;
		uint8_t seq = onrp_mac_parent_app_seq(n->pt, &sink);

		if (sink != 0U) {
			onrp_cdd_parent(&n->cdd, parent(n), sink, seq, now);
		}
	}
	onrp_cdd_poll(&n->cdd, now);
	onrp_ota_poll(&n->ota, now);
	c = node_all_poll(n, now);
	a = node_peer_poll(n, now);
	c = c == 0U ? a : (a == 0U || c < a ? c : a);
	n->svc_busy = false;
	a = onrp_cdd_due_ms(&n->cdd, now);
	b = onrp_ota_due_ms(&n->ota);
	a = a == 0U ? b : (b == 0U || a < b ? a : b);
	return a == 0U ? c : (c == 0U || a < c ? a : c);
}

void node_wake(struct onrp_node *n)
{
	struct onrp_mac *m = clock_of(n);
	uint64_t svc = node_svc_poll(n) * ONRP_PHY_TICKS_PER_MS;
	/* Rounded up: at the wake-up the data service's clock (µs, rounded
	 * down) has reached the time. */
	uint64_t arq = (n->arq_due * ONRP_PHY_TICKS_PER_MS + 999U) / 1000U;
	uint64_t due = arq == 0U ? svc : (svc == 0U || arq < svc ? arq : svc);

	if (m != NULL && due != n->wake) {
		n->wake = due;
		onrp_mac_wake_at(m, due);
	}
}
