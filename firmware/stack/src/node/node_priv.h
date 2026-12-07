// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The node's files among themselves (plan 4.5n): not an API. */

#ifndef ONRP_NODE_PRIV_H_
#define ONRP_NODE_PRIV_H_

#include <onrp/node.h>

/* An instance it has that runs. */
static inline bool node_on(const struct onrp_mac *m)
{
	return m != NULL && m->running;
}

/* What the node keeps (keys, Power Const, own cost) into one instance. */
void node_give(struct onrp_node *n, struct onrp_mac *mac);
/* Its instances set up anew (stopped, locked): onrp_mac_init() on their
 * environments with its identity and settings, then what it keeps. */
int node_reinit(struct onrp_node *n);
/* An event for the node's thread (node_evt.c): queued by the
 * environment, or run at once. */
void node_post(struct onrp_node *n, const struct onrp_node_evt *e);
/* node_ind.c: QoS 1 — finished messages to the sent hook, the next wake-up
 * (the lock held). */
void node_arq(struct onrp_node *n);
/* The link: the hook in the node's thread. */
void node_link(struct onrp_node *n, enum onrp_node_link state);
/* The environment's lock (none in one thread) and store. */
void node_lock(struct onrp_node *n);
void node_unlock(struct onrp_node *n);
void node_kept(struct onrp_node *n);

#endif /* ONRP_NODE_PRIV_H_ */
