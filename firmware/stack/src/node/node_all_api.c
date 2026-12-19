// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: a message to all, the sink's call (<onrp/sink.h>,
 * <onrp/node_all.h>; node_all.c holds it and hands it on). In the
 * caller's thread, under the environment's lock.
 */

#include <errno.h>

#include <onrp/sink.h>

#include "node_priv.h"

_Static_assert(ONRP_SINK_BROADCAST_LEN_MAX == ONRP_NODE_ALL_MAX, "one limit");

int node_all_ep(const struct onrp_node *n, uint16_t ep)
{
	for (uint8_t i = 0; i < n->cfg.endpoint_count; i++) {
		if (n->cfg.endpoints[i] == ep) {
			return 0;
		}
	}
	return -ENOENT;
}

uint16_t node_all_next(struct onrp_node *n)
{
	struct onrp_node_all *a = &n->all;

	if (!a->seeded) { /* a sink that restarted: no number of before */
		a->seq = (uint16_t)n->ft->env->random(n->ft->env->ctx);
		a->seeded = true;
	}
	a->seq = a->seq == UINT16_MAX ? 1U : a->seq + 1U;
	return a->seq;
}

int onrp_sink_broadcast(struct onrp_node *n, uint16_t ep, const void *data, size_t len)
{
	const struct onrp_node_hooks *h;
	struct onrp_node_out out = {.to = ONRP_MAC_LONG_ID_BROADCAST, .endpoint = ep,
				    .qos = ONRP_NODE_QOS_0, .data = data, .len = len};
	struct onrp_node_all_msg *m;
	int r;

	if (n == NULL || !n->attached || n->cfg.role != ONRP_NODE_ROLE_SINK || data == NULL) {
		return -EINVAL;
	}
	r = node_all_ep(n, ep);
	if (r != 0) {
		return r;
	}
	if (len == 0 || len > ONRP_SINK_BROADCAST_LEN_MAX) {
		return -EMSGSIZE;
	}
	h = n->cfg.hooks;
	if (h != NULL && h->before_send != NULL &&
	    h->before_send(n->cfg.user, &out) != ONRP_NODE_GO) {
		return -EPERM;
	}
	node_lock(n);
	if (!node_on(n->ft)) {
		r = -EAGAIN;
	} else if (n->all.msg[0].used && n->all.msg[1].used) {
		r = -ENOBUFS;
	} else {
		m = node_all_hold(n, ep, node_all_next(n), 1, out.data, out.len);
		if (m == NULL) {
			r = -EAGAIN; /* no node to give it to */
		} else {
			r = m->handle = onrp_net_handle_new(&n->net);
			node_wake(n);
		}
	}
	node_unlock(n);
	return r;
}
