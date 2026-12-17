// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: its broadcast window (rules R2, M1;
 * <onrp/node_adv.h>), for a stream of SDUs to all: the sink opens and
 * closes its cell's window and sends into it (the data service,
 * net_bcast.c). The MAC tells the children and sends; a router's own
 * window follows its parent's (ft_win.c), and it passes on what it hears
 * there. No app's API: an app's message to all is node_all.c. In the
 * caller's thread, under the environment's lock.
 */

#include <errno.h>
#include <string.h>

#include <onrp/node.h>
#include <onrp/node_adv.h>

#include "node_priv.h"

static bool sink(const struct onrp_node *n)
{
	return n->cfg.role == ONRP_NODE_ROLE_SINK;
}

int onrp_node_win_open(struct onrp_node *n, const uint32_t *members, size_t count)
{
	int err;

	if (n == NULL || !n->attached || !sink(n) || !node_on(n->ft)) {
		return -EINVAL; /* a router's follows its parent's (ft_win.c) */
	}
	node_lock(n);
	err = onrp_mac_win_open(n->ft, members, count);
	node_unlock(n);
	return err;
}

int onrp_node_win_close(struct onrp_node *n)
{
	int err;

	if (n == NULL || !n->attached || !sink(n) || n->ft == NULL) {
		return -EINVAL;
	}
	node_lock(n);
	err = onrp_mac_win_close(n->ft);
	node_unlock(n);
	return err;
}

int onrp_node_win_status(struct onrp_node *n, struct onrp_mac_win_status *st)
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

int onrp_node_win_send(struct onrp_node *n, uint16_t ep, const void *data, size_t len)
{
	const struct onrp_node_hooks *h;
	struct onrp_node_out out = {.to = ONRP_MAC_LONG_ID_BROADCAST, .endpoint = ep,
				    .qos = ONRP_NODE_QOS_0, .data = data, .len = len};
	int r;

	if (n == NULL || !n->attached || !sink(n)) {
		return -EINVAL;
	}
	h = n->cfg.hooks;
	if (h != NULL && h->before_send != NULL &&
	    h->before_send(n->cfg.user, &out) != ONRP_NODE_GO) {
		return -EPERM;
	}
	node_lock(n);
	r = onrp_net_send_all(&n->net, n->ft, out.endpoint, out.data, out.len);
	node_unlock(n);
	return r;
}

size_t onrp_node_win_max(struct onrp_node *n, uint16_t ep)
{
	size_t m;

	if (n == NULL || !n->attached || !sink(n)) {
		return 0;
	}
	node_lock(n);
	m = onrp_net_send_all_max(&n->net, n->ft, ep);
	node_unlock(n);
	return m;
}
