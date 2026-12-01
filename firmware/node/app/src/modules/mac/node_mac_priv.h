// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* node_mac internals shared by its files (not an API). */

#ifndef NODE_MAC_PRIV_H_
#define NODE_MAC_PRIV_H_

#include <onrp/mac/zephyr.h>

/* The instance's Zephyr shell (node_mac.c). */
struct onrp_mac_zephyr *node_mac_zephyr(void);

/* The keys held in RAM into a new instance (start); 0 without keys
 * (node_mac_keys.c). */
int node_mac_keys_give(struct onrp_mac *m);

#endif /* NODE_MAC_PRIV_H_ */
