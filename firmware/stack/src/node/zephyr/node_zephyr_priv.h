// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The node on Zephyr, its files among themselves (plan 4.5n-2). */

#ifndef ONRP_NODE_ZEPHYR_PRIV_H_
#define ONRP_NODE_ZEPHYR_PRIV_H_

#include <onrp/node.h>

/* What the node keeps (keys, own cost): from the settings into the node
 * at init; to them on every change (the environment's kept, ctx = the
 * node). No-ops without CONFIG_ONRP_NODE_STORE. */
void node_zephyr_store_load(struct onrp_node *n);
void node_zephyr_store_save(void *ctx);

#endif /* ONRP_NODE_ZEPHYR_PRIV_H_ */
