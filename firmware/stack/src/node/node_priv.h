// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The node's files among themselves (plan 4.5n): not an API. */

#ifndef ONRP_NODE_PRIV_H_
#define ONRP_NODE_PRIV_H_

#include <onrp/node.h>

/* What the node keeps (keys, Power Const, own cost) into one instance. */
void node_give(struct onrp_node *n, struct onrp_mac *mac);
/* The link hook, if any. */
void node_link(struct onrp_node *n, enum onrp_node_link state);

#endif /* ONRP_NODE_PRIV_H_ */
