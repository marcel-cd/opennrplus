// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: a message from one node to another under another gateway of
 * the network (rule D2, <onrp/node_peer.h>), the sink's calls
 * (<onrp/sink.h>). In the caller's thread, under the environment's lock.
 *
 *  - Its app says whether other gateways are reached (through the gateway
 *    host and the cloud): then a destination the sink has no path to goes
 *    to the app (node_peer_sink.c) instead of down its own tree.
 *  - The sink that has the destination sends it down as its own, from the
 *    sender, with the hops and the delay it came with: the delay is its
 *    age, the way down gets what is left of its life (cvg.arq_life_ms).
 *    Its sent report is the app's, to be told to the first gateway.
 *  - The first sink tells the sender what became of it (QoS 1), as for a
 *    message it turned itself.
 */

#include <errno.h>

#include <onrp/cvg/ep.h>
#include <onrp/sink.h>

#include "node_priv.h"

static bool sink(const struct onrp_node *n)
{
	return n != NULL && n->attached && n->cfg.role == ONRP_NODE_ROLE_SINK;
}

static bool node_id(uint32_t id)
{
	return id != 0U && id < ONRP_NODE_BACKEND;
}

int onrp_sink_other_gateways_set(struct onrp_node *n, bool on)
{
	if (!sink(n)) {
		return -EINVAL;
	}
	node_lock(n);
	n->peer.others = on;
	node_unlock(n);
	return 0;
}

int onrp_sink_send_from(struct onrp_node *n, const struct onrp_node_msg *m)
{
	uint8_t hdr[ONRP_NODE_PEER_FROM_HDR];
	uint32_t life;
	int h;

	if (!sink(n) || m == NULL || (m->data == NULL && m->len != 0U) || !node_id(m->from) ||
	    !node_id(m->to) || m->to == m->from || m->to == n->net.long_id ||
	    m->qos > ONRP_NODE_QOS_1) {
		return -EINVAL;
	}
	if (m->len > ONRP_NODE_PEER_MAX) {
		return -EMSGSIZE;
	}
	hdr[0] = ONRP_NODE_PEER_FROM;
	node_peer_put32(&hdr[1], m->from);
	hdr[5] = (uint8_t)(m->endpoint >> 8);
	hdr[6] = (uint8_t)m->endpoint;
	hdr[7] = m->hops;
	node_peer_put32(&hdr[8], m->delay_ms < 0 ? 0xFFFFFFFFU : (uint32_t)m->delay_ms);
	node_lock(n);
	life = n->net.cfg.arq_life_ms;
	if (!node_on(n->ft)) {
		h = -EAGAIN;
	} else if (m->delay_ms >= 0 && (uint32_t)m->delay_ms >= life) {
		h = -ETIMEDOUT; /* its life is over (D2) */
	} else {
		h = onrp_net_send_pre(&n->net, n->ft, m->to,
				      m->qos == ONRP_NODE_QOS_1 ? ONRP_CVG_EP_PEER_Q1 : ONRP_CVG_EP_PEER,
				      hdr, sizeof(hdr), m->data, m->len);
		if (h > 0) {
			if (m->delay_ms >= 0) {
				onrp_net_life_left(&n->net, n->ft, h, life - (uint32_t)m->delay_ms);
			}
			n->peer.far++;
			node_arq(n); /* QoS 1: its first wake-up */
		}
	}
	node_unlock(n);
	return h;
}

int onrp_sink_tell(struct onrp_node *n, uint32_t to, uint16_t num, bool delivered)
{
	int r;

	if (!sink(n) || !node_id(to) || to == n->net.long_id) {
		return -EINVAL;
	}
	node_lock(n);
	r = node_on(n->ft) ? node_peer_word(n, to, num, delivered) : -EAGAIN;
	node_unlock(n);
	return r;
}
