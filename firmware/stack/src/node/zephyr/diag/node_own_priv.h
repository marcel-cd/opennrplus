// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The node's own messages to the backend, their files among themselves
 * (CONFIG_ONRP_NODE_DIAG; node_own.c). */

#ifndef ONRP_NODE_OWN_PRIV_H_
#define ONRP_NODE_OWN_PRIV_H_

#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/node.h>

#include "diagnostics_001.pb.h"

/* The device's node (node_own.c). */
struct onrp_node *node_own_node(void);

/* The diagnostics (node_diag.c): on for `seconds` (0: off, at most a
 * day), a round every interval_s (10 s to 1 h). */
void node_diag_command(uint32_t seconds, uint32_t interval_s);
/* One round (node_diag_round.c): 0, -EAGAIN not in the network, or the
 * send's error. After a reset the next round is full. */
int node_diag_round(uint32_t seq, uint32_t interval_s);
void node_diag_round_reset(void);

/* The node's values for a round (node_diag_sys.c). What the MAC status
 * has not: Key Index, Power Const, pledge, TX power. */
void node_diag_mac_extra(onrp_diag_MacState *o);
/* The node itself: versions, reset cause, its power setting into o; the
 * uptime into y (it moves). */
void node_diag_system(onrp_diag_System *o, onrp_diag_Sync *y);
/* The node's instances, under its lock: the PT's status; a router's
 * running FT (its cell) — its status into st, or with st NULL its child
 * i into c. -ENODEV: none. */
int node_diag_pt_status(struct onrp_mac_status *st);
int node_diag_cell(struct onrp_mac_status *st, unsigned int i, struct onrp_mac_child_info *c);

#endif /* ONRP_NODE_OWN_PRIV_H_ */
