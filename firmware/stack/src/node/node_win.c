// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: its broadcast window (plan 7.1b, rules R2, M1). The app opens
 * and closes its cell's window (the sink's, a router's: the FT); the sink
 * sends a message to all into it (the data service, net_bcast.c). The MAC
 * tells the children and sends; a router passes on what it hears in its
 * parent's window while its own is open. In the caller's thread, under
 * the environment's lock.
 */

#include <errno.h>
#include <string.h>

#include <onrp/node.h>
#include <onrp/sink.h>

#include "node_priv.h"

int onrp_sink_broadcast_open(struct onrp_node *n, const uint32_t *members, size_t count)
{
	int err;

	if (n == NULL || !n->attached || !node_on(n->ft)) {
		return -EINVAL;
	}
	node_lock(n);
	err = onrp_mac_win_open(n->ft, members, count);
	node_unlock(n);
	return err;
}

int onrp_sink_broadcast_close(struct onrp_node *n)
{
	int err;

	if (n == NULL || !n->attached || n->ft == NULL) {
		return -EINVAL;
	}
	node_lock(n);
	err = onrp_mac_win_close(n->ft);
	node_unlock(n);
	return err;
}

int onrp_sink_broadcast_status(struct onrp_node *n, struct onrp_mac_win_status *st)
{
	struct onrp_mac_win_status p;

	if (n == NULL || !n->attached || st == NULL) {
		return -EINVAL;
	}
	memset(st, 0, sizeof(*st));
	node_lock(n);
	if (n->ft != NULL) {
		(void)onrp_mac_win_status(n->ft, st);
	}
	if (n->pt != NULL && onrp_mac_win_status(n->pt, &p) == 0) {
		st->listening = p.listening;
		st->parent = p.parent;
		st->rx = p.rx;
		st->got = p.got;
	}
	node_unlock(n);
	return 0;
}

int onrp_sink_broadcast(struct onrp_node *n, uint16_t ep, const void *data, size_t len)
{
	const struct onrp_node_hooks *h;
	struct onrp_node_out out = {.to = ONRP_MAC_LONG_ID_BROADCAST, .ep = ep,
				    .qos = ONRP_NODE_QOS_0, .data = data, .len = len};
	int r;

	if (n == NULL || !n->attached || n->cfg.role != ONRP_NODE_ROLE_SINK) {
		return -EINVAL;
	}
	h = n->cfg.hooks;
	if (h != NULL && h->before_send != NULL &&
	    h->before_send(n->cfg.user, &out) != ONRP_NODE_GO) {
		return -EPERM;
	}
	node_lock(n);
	r = onrp_net_send_all(&n->net, n->ft, out.ep, out.data, out.len);
	node_unlock(n);
	return r;
}

size_t onrp_sink_broadcast_max(struct onrp_node *n, uint16_t ep)
{
	size_t m;

	if (n == NULL || !n->attached || n->cfg.role != ONRP_NODE_ROLE_SINK) {
		return 0;
	}
	node_lock(n);
	m = onrp_net_send_all_max(&n->net, n->ft, ep);
	node_unlock(n);
	return m;
}
