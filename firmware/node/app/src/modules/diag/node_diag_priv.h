// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* node_diag internals shared by its files (not an API). */

#ifndef NODE_DIAG_PRIV_H_
#define NODE_DIAG_PRIV_H_

#include "diagnostics_001.pb.h"

#include <stdint.h>

/* What the MAC status has not: Key Index, Power Const, pledge, MCS, TX
 * power (node_diag_sys.c). */
void node_diag_mac_extra(onrp_diag_MacState *o);
/* The node itself: versions, reset cause, `mac power` into o; uptime,
 * battery into y (they move). */
void node_diag_system(onrp_diag_System *o, onrp_diag_Sync *y);

/* One round (node_diag_round.c): 0, -EAGAIN not in the network, or the
 * send's error. After a reset the next round is full. */
int node_diag_round(uint32_t seq, uint32_t interval_s);
void node_diag_round_reset(void);

#endif /* NODE_DIAG_PRIV_H_ */
