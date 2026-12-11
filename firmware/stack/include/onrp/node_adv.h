// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node for the stack's own firmwares, its environments and its tests:
 * setting it up on an environment, a pledge's start, role and identity,
 * its cell's channel, the building blocks below it, the update file's
 * store. Not for apps, and in no API page.
 */

#ifndef ONRP_NODE_ADV_H_
#define ONRP_NODE_ADV_H_

#include <onrp/node.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Set up (nothing on air); env runs it. 0, -EINVAL, -ENOTSUP (may_route
 * without CONFIG_ONRP_NODE_ROUTING). On Zephyr: onrp_node_init(). */
int onrp_node_init_env(struct onrp_node *n, const struct onrp_node_cfg *cfg,
		       const struct onrp_node_env *env);
/* A node: start as a pledge (plan 4.3b) — without MAC keys and Power
 * Const, on a join link that carries the CoJP endpoint only, at an FT
 * that announces joining in one of the networks s names (NULL: its own).
 * The next onrp_node_start() starts it with its keys again. */
int onrp_node_start_pledge(struct onrp_node *n, const struct onrp_mac_pledge_search *s);
/* While stopped: a node or the sink, from the next start; the instance
 * and the data service start anew. -EBUSY running, -EINVAL a sink that
 * may route. */
int onrp_node_role_set(struct onrp_node *n, enum onrp_node_role role);
/* While stopped: a new Long RD ID and Network ID (0: unchanged), from
 * the next start; the data service starts anew. -EBUSY running. */
int onrp_node_identity_set(struct onrp_node *n, uint32_t long_id, uint32_t network_id);
/* The node's cell — the sink's, a router's — changes its channel without
 * a break (rule F1): to `channel`, 0: to the best other one of a scan it
 * runs now. Announced for mesh.channel_lead_s, then every child that
 * heard it changes with it. -EALREADY one is under way, -EINVAL no cell
 * runs. */
int onrp_node_channel_move(struct onrp_node *n, uint16_t channel);
/* A node its cell routed for, as the node kept it across a restart (rule
 * E1, onrp_mac_routed_for_set()): its environment's store gives it before
 * the start; onrp_node_routed_for() is what to keep (the kept hook). */
int onrp_node_routed_for_set(struct onrp_node *n, uint32_t long_id);
uint32_t onrp_node_routed_for(const struct onrp_node *n);

/* ---- The update file's store (the platform's) --------------------------------- */

/* The store of the update file, NULL none. */
int onrp_node_update_store(struct onrp_node *n, const struct onrp_ota_store *s);
/* The store holds a whole update file of `total` octets (the sink's from
 * its host; a node's after a restart): checked, then passed on. */
int onrp_node_update_hold(struct onrp_node *n, uint32_t total);
/* A read of the store that answered -EINPROGRESS is done (len or < 0). */
void onrp_node_update_read_done(struct onrp_node *n, int result);

/* ---- The building blocks ------------------------------------------------------ */

/* The instances (NULL: the role has none). Outside the environment's
 * thread, only between onrp_node_lock() and onrp_node_unlock(). */
struct onrp_mac *onrp_node_pt(struct onrp_node *n);
struct onrp_mac *onrp_node_ft(struct onrp_node *n);
struct onrp_net *onrp_node_net(struct onrp_node *n);
void onrp_node_lock(struct onrp_node *n);
void onrp_node_unlock(struct onrp_node *n);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_ADV_H_ */
