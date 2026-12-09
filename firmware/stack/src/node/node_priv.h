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

/* node_svc.c: CDD and the update on the node (doc/stack/cdd.org,
 * update.org). The MAC's clock in ms; set up (CDD anew with the role and
 * identity; the update once); a message on their endpoints (true: theirs);
 * an indication they hear; what is due now and when next (ms, 0 none);
 * the MAC's one wake-up: the earliest of theirs and QoS 1's. */
uint64_t node_ms(const struct onrp_node *n);
void node_svc_init(struct onrp_node *n);
void node_svc_update_init(struct onrp_node *n);
struct onrp_net_rx;
bool node_svc_data(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_net_rx *rx);
void node_svc_ind(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_mac_ind *ind);
uint64_t node_svc_poll(struct onrp_node *n);
void node_wake(struct onrp_node *n);
/* Its FT's buffers and fill for the update's transfer TBs (7.1c). */
void node_svc_xfer(struct onrp_node *n, struct onrp_mac *ft);

#endif /* ONRP_NODE_PRIV_H_ */
