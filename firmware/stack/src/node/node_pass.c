// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: the update's pass on its MAC and data service (doc/stack/
 * update.org, "Several children at once"; <onrp/ota.h> struct
 * onrp_ota_port). Any node with an FT — the gateway, a router — opens its
 * own broadcast window for the children in a pass (<onrp/mac/win.h>) and
 * sends the blocks into it to them only (onrp_net_send_cell()); a child
 * reads its parent's window from its PT. In the node's context, under its
 * lock (the entity calls from there).
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/net.h>
#include <onrp/node.h>

#include "node_priv.h"

static int pass_open(void *ctx, const uint32_t *ids, int n)
{
	struct onrp_node *node = ctx;

	return node->ft != NULL ? onrp_mac_win_open(node->ft, ids, (size_t)n) : -ENODEV;
}

static void pass_close(void *ctx)
{
	struct onrp_node *node = ctx;

	if (node->ft != NULL) {
		(void)onrp_mac_win_close(node->ft);
	}
}

static int pass_send(void *ctx, const uint8_t *msg, size_t len)
{
	struct onrp_node *node = ctx;

	return node->ft != NULL ? onrp_net_send_cell(&node->net, node->ft, ONRP_CVG_EP_OTA, msg, len)
				: -ENODEV;
}

static size_t pass_room(void *ctx, uint8_t *told, uint8_t *total, uint8_t *queued)
{
	struct onrp_node *node = ctx;
	struct onrp_mac_win_status st;

	*told = *total = *queued = 0;
	if (node->ft == NULL || onrp_mac_win_status(node->ft, &st) != 0 || !st.open) {
		return 0;
	}
	*told = st.told;
	*total = st.total;
	*queued = st.queued;
	return onrp_net_send_cell_max(&node->net, node->ft, ONRP_CVG_EP_OTA);
}

static bool parent_win(void *ctx)
{
	struct onrp_node *node = ctx;
	struct onrp_mac_win_status st;

	return node->pt != NULL && onrp_mac_win_status(node->pt, &st) == 0 && st.listening;
}

void node_pass_port(struct onrp_ota_port *op)
{
	op->pass_open = pass_open;
	op->pass_close = pass_close;
	op->pass_send = pass_send;
	op->pass_room = pass_room;
	op->parent_win = parent_win;
}
