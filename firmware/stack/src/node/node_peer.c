// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: a message to another node (rule D2, <onrp/node_peer.h>), a
 * member's side. In the caller's thread or the radio's context, under the
 * environment's lock.
 *
 *  - A member sends it to the backend address on ONRP_CVG_EP_PEER (QoS 1:
 *    ONRP_CVG_EP_PEER_Q1), the other node's Long RD ID and the app's
 *    endpoint in front. The sink turns it (node_peer_sink.c).
 *  - To all: the broadcast address in front, QoS 0 only (who missed it
 *    is not known: no node answers a message to all, M1); the sink sends
 *    it to all (node_all.c).
 *  - A member takes one from the sink only: its app gets it as from the
 *    sender, with the hops and the delay of the whole way.
 *  - QoS 1 is end to end: the way up confirmed is not yet delivered. The
 *    sender waits for the sink's word and tells its app then; no word
 *    within the message's life (cvg.arq_life_ms, the whole way's, D2) and
 *    ONRP_NODE_PEER_GRACE_MS after it was sent: not delivered.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <onrp/cvg/ep.h>

#include "node_priv.h"

uint16_t node_peer_get16(const uint8_t *p)
{
	return (uint16_t)(p[0] << 8 | p[1]);
}

uint32_t node_peer_get32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

void node_peer_put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static void tell(struct onrp_node *n, int handle, bool delivered)
{
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_SENT};

	e.sent.handle = handle;
	e.sent.delivered = delivered;
	node_post(n, &e);
}

int node_peer_send(struct onrp_node *n, uint32_t to, uint16_t ep, uint8_t qos, const uint8_t *data,
		   size_t len)
{
	struct onrp_node_peer *p = &n->peer;
	const bool q1 = qos == ONRP_NODE_QOS_1;
	uint8_t hdr[ONRP_NODE_PEER_TO_HDR];
	int slot = -1;
	int h;

	if (to == 0U || to == ONRP_NODE_BACKEND || to == n->net.long_id ||
	    (to == ONRP_NODE_BROADCAST && q1)) {
		return -EINVAL; /* nobody, the backend's address, itself; to all unconfirmed */
	}
	if (node_all_ep(n, ep) != 0) {
		return -ENOENT;
	}
	if (len > (to == ONRP_NODE_BROADCAST ? ONRP_NODE_ALL_MAX : ONRP_NODE_PEER_MAX)) {
		return -EMSGSIZE;
	}
	for (int i = 0; q1 && i < (int)ONRP_NODE_PEER_WAIT && slot < 0; i++) {
		slot = p->wait[i].handle == 0 ? i : -1;
	}
	if (q1 && slot < 0) {
		return -ENOBUFS; /* as many wait for the sink's word as it holds */
	}
	p->num = (uint16_t)(p->num + 1U);
	hdr[0] = ONRP_NODE_PEER_TO;
	node_peer_put32(&hdr[1], to);
	hdr[5] = (uint8_t)(ep >> 8);
	hdr[6] = (uint8_t)ep;
	hdr[7] = (uint8_t)(p->num >> 8);
	hdr[8] = (uint8_t)p->num;
	h = onrp_net_send_pre(&n->net, n->pt, ONRP_NODE_BACKEND,
			      q1 ? ONRP_CVG_EP_PEER_Q1 : ONRP_CVG_EP_PEER, hdr, sizeof(hdr), data, len);
	if (h > 0) {
		p->out++;
		if (q1) {
			p->wait[slot].handle = h;
			p->wait[slot].num = p->num;
			p->wait[slot].up = false;
			p->wait[slot].until_ms =
				node_ms(n) + n->net.cfg.arq_life_ms + ONRP_NODE_PEER_GRACE_MS;
		}
	}
	return h;
}

/* One from the sink: to the app as from the sender. */
static void from(struct onrp_node *n, const struct onrp_net_rx *rx)
{
	const uint8_t *d = rx->data;
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_DATA};
	uint32_t up_ms;
	uint16_t ep;

	if (rx->len < ONRP_NODE_PEER_FROM_HDR) {
		n->peer.refused++;
		return;
	}
	ep = node_peer_get16(&d[5]);
	if (node_all_ep(n, ep) != 0) {
		n->peer.refused++; /* not one of the app's endpoints */
		return;
	}
	up_ms = node_peer_get32(&d[8]);
	e.msg = (struct onrp_node_msg){
		.endpoint = ep, .from = node_peer_get32(&d[1]),
		.data = &d[ONRP_NODE_PEER_FROM_HDR], .len = rx->len - ONRP_NODE_PEER_FROM_HDR,
		.rssi_dbm = (int16_t)(rx->rssi_2 / 2), .snr_db = (int8_t)(rx->snr / 4),
		.tx_power_dbm = rx->tx_power_dbm,
		.delay_ms = up_ms == 0xFFFFFFFFU || !rx->has_delay
				    ? ONRP_NODE_DELAY_UNKNOWN
				    : (int32_t)(up_ms + (rx->delay_us + 500U) / 1000U),
		.hops = (uint8_t)(d[7] + rx->route.hop_count),
		.qos = rx->ep == ONRP_CVG_EP_PEER_Q1 ? ONRP_NODE_QOS_1 : ONRP_NODE_QOS_0};
	n->peer.in++;
	node_post(n, &e);
}

/* The sink's word on one of ours. */
static void result(struct onrp_node *n, const struct onrp_net_rx *rx)
{
	struct onrp_node_peer *p = &n->peer;
	uint16_t num;

	if (rx->len < ONRP_NODE_PEER_RESULT_LEN) {
		p->refused++;
		return;
	}
	num = node_peer_get16(&rx->data[1]);
	for (unsigned int i = 0; i < ONRP_NODE_PEER_WAIT; i++) {
		if (p->wait[i].handle != 0 && p->wait[i].up && p->wait[i].num == num) {
			tell(n, p->wait[i].handle, rx->data[3] != 0U);
			p->wait[i].handle = 0;
			return;
		}
	}
}

void node_peer_rx(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_net_rx *rx)
{
	if (rx->len == 0) {
		n->peer.refused++;
		return;
	}
	if (n->cfg.role == ONRP_NODE_ROLE_SINK) {
		node_peer_turn(n, rx);
		return;
	}
	if (mac != n->pt || rx->src != ONRP_NODE_BACKEND) {
		n->peer.refused++; /* from the sink only */
		return;
	}
	if (rx->data[0] == ONRP_NODE_PEER_FROM) {
		from(n, rx);
	} else if (rx->data[0] == ONRP_NODE_PEER_RESULT) {
		result(n, rx);
	} else {
		n->peer.refused++;
	}
}

bool node_peer_sent(struct onrp_node *n, int handle, bool delivered)
{
	struct onrp_node_peer *p = &n->peer;

	if (n->cfg.role == ONRP_NODE_ROLE_SINK) {
		return node_peer_sink_sent(n, handle, delivered);
	}
	for (unsigned int i = 0; i < ONRP_NODE_PEER_WAIT; i++) {
		if (p->wait[i].handle != handle || p->wait[i].up) {
			continue;
		}
		if (!delivered) {
			p->wait[i].handle = 0; /* the way up failed: the app hears it now */
			return false;
		}
		p->wait[i].up = true;
		node_wake(n);
		return true;
	}
	return false;
}

uint64_t node_peer_poll(struct onrp_node *n, uint64_t now)
{
	struct onrp_node_peer *p = &n->peer;
	uint64_t next = 0;

	if (n->cfg.role == ONRP_NODE_ROLE_SINK) {
		return node_peer_sink_poll(n);
	}
	for (unsigned int i = 0; i < ONRP_NODE_PEER_WAIT; i++) {
		if (p->wait[i].handle == 0 || !p->wait[i].up) {
			continue;
		}
		if (p->wait[i].until_ms <= now) {
			p->late++;
			tell(n, p->wait[i].handle, false);
			p->wait[i].handle = 0;
		} else if (next == 0U || p->wait[i].until_ms < next) {
			next = p->wait[i].until_ms;
		}
	}
	return next;
}

void node_peer_reset(struct onrp_node *n)
{
	struct onrp_node_peer *p = &n->peer;

	/* Those waiting for the sink's word: not delivered as far as it
	 * knows. The way up's still in the data service end there. */
	for (unsigned int i = 0; i < ONRP_NODE_PEER_WAIT; i++) {
		if (p->wait[i].handle != 0 && p->wait[i].up) {
			tell(n, p->wait[i].handle, false);
		}
		p->wait[i].handle = 0;
	}
	memset(p->way, 0, sizeof(p->way));
}

int onrp_node_peer_format(const struct onrp_node *n, char *buf, size_t cap)
{
	const struct onrp_node_peer *p = &n->peer;

	return snprintf(buf, cap,
			"node to node: sent %u, received %u, turned %u, to other gateways %u, from "
			"them %u, refused %u, no word in time %u",
			(unsigned int)p->out, (unsigned int)p->in, (unsigned int)p->turned,
			(unsigned int)p->away, (unsigned int)p->far, (unsigned int)p->refused,
			(unsigned int)p->late);
}
