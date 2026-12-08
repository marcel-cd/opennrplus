// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_auto — a node without a network looks for one by itself: the
 * app's choice of when to join (the stack only joins, <onrp/node_join.h>).
 * No membership and no keys: a join at boot, and after one that ended
 * without a network another after a pause, 30 s doubling up to
 * CONFIG_ONRP_NODE_JOIN_AUTO_PAUSE_MAX_S (0: only the button and `join
 * start`). This is the node's join intent (doc/architecture.org J2) while
 * it has no network; a gateway still admits it only while joining is open
 * there (J1, J2). A member never starts one here: its MAC searches its
 * own network. `mac auto off` turns it off too (the bench keeps the
 * radio for its tools).
 */

#ifndef JOIN_AUTO_H_
#define JOIN_AUTO_H_

#include <stdint.h>

#if defined(CONFIG_ONRP_NODE_JOIN)

/* At boot, after the radio is up: without a network, a join now. */
void join_auto_init(void);
/* The button, `join start`: a join now, the pauses from their first
 * again, a stopped search on again. onrp_node_join()'s result. */
int join_auto_now(void);
/* `join stop`: the running join ends, and none starts by itself until
 * join_auto_now() or a restart. */
void join_auto_stop(void);
/* `join forget`: the node has no network now; it looks for one after
 * the first pause. */
void join_auto_left(void);
/* Seconds until the next join starts by itself; -1: none planned. */
int32_t join_auto_next_s(void);

#else

static inline void join_auto_init(void)
{
}

#endif

#endif /* JOIN_AUTO_H_ */
