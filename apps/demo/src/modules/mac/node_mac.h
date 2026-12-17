// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — the board's node (<onrp/node.h>): the app's side of it — its
 * configuration, its hooks, the LED's link events. The stack brings the
 * radio up, runs the MAC, its data service and its keys, joins a network
 * and has the shell commands (`mac`, `join`, `id`). Logs every
 * indication. Data: node_data.h.
 */

#ifndef NODE_MAC_H_
#define NODE_MAC_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/node.h>

/* Set the node up and bring the radio up (blocking). */
int node_mac_init(void);
/* The node, for <onrp/node.h>. */
struct onrp_node *node_mac_node(void);
/* onrp_node_start(): a board without a network joins one by itself.
 * -ECANCELED: ping-pong runs or the radio is off. */
int node_mac_start(void);
int node_mac_stop(void);
bool node_mac_running(void);

/* The device has joined a network. */
bool node_mac_member(void);
/* A member with its link up (not a join's link). */
bool node_mac_linked(void);
/* The Join Response's report interval, s; 0: none given. */
uint32_t node_mac_report_interval_s(void);

#endif /* NODE_MAC_H_ */
