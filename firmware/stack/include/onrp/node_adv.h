// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node for the stack's own firmwares, its environments and its tests:
 * setting it up on an environment, a pledge's start, role and identity,
 * its cell's channel, the building blocks below it. Not for apps, and in
 * no API page. The update file's store: <onrp/ota_store.h>.
 */

#ifndef ONRP_NODE_ADV_H_
#define ONRP_NODE_ADV_H_

#include <onrp/node.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Set up (nothing on air); env runs it. 0, -EINVAL, -ENOTSUP (a role the
 * build has no memory for, <onrp/node.h>). On Zephyr: onrp_node_init(). */
int onrp_node_init_env(struct onrp_node *n, const struct onrp_node_cfg *cfg,
		       const struct onrp_node_env *env);
/* onrp_node_start() and onrp_node_stop() without the join's part: the
 * node starts with what it holds, also without a network's keys (a bench
 * network), and stops while the join's own tries go on. For the join
 * itself and a firmware that decides about joining by itself. */
int onrp_node_start_plain(struct onrp_node *n);
int onrp_node_stop_plain(struct onrp_node *n);
/* A node: start as a pledge — without MAC keys and Power
 * Const, on a join link that carries the CoJP endpoint only, at an FT
 * that announces joining in one of the networks s names (NULL: its own);
 * s->member: at any FT of its own network (a member coming back after a
 * key change it missed, K2). The next onrp_node_start() starts it with
 * its keys again. */
int onrp_node_start_pledge(struct onrp_node *n, const struct onrp_mac_pledge_search *s);
/* While stopped: a node or the sink, from the next start; the instance
 * and the data service start anew. -EBUSY running, -EINVAL a sink that
 * may route, -ENOTSUP a role the build has no memory for (<onrp/node.h>). */
int onrp_node_role_set(struct onrp_node *n, enum onrp_node_role role);
/* While stopped: a new Long RD ID and Network ID (0: unchanged), from
 * the next start; the data service starts anew. -EBUSY running. */
int onrp_node_identity_set(struct onrp_node *n, uint32_t long_id, uint32_t network_id);
/* The node's cell — the sink's, a router's — changes its channel without
 * a break (rule F1): to `channel`, 0: to the best other one of a scan it
 * runs now. Announced for mesh.channel_lead_s, then every child that
 * heard it changes with it. A scan that finds no whole frame without work
 * of the cell's own is left out: nothing changes, the MAC's log says so,
 * and it can be asked for again. -EALREADY one is under way, -EINVAL no
 * cell runs. */
int onrp_node_channel_move(struct onrp_node *n, uint16_t channel);
/* A node its cell routed for, as the node kept it across a restart (rule
 * E1, onrp_mac_routed_for_set()): its environment's store gives it before
 * the start; onrp_node_routed_for() is what to keep (the kept hook). */
int onrp_node_routed_for_set(struct onrp_node *n, uint32_t long_id);
uint32_t onrp_node_routed_for(const struct onrp_node *n);

/* The sink: the number its configuration data has now (0 to 255, 0 none);
 * the next onrp_sink_config_data_set() gives the one after it (255: 1).
 * For a sink whose host is the master of the network's state and counts
 * the changes itself (the gateway's radio): after a restart the data has
 * the number the nodes hold, and none fetches what it has. Without it a
 * sink numbers from a random number on. -EINVAL not the sink. */
int onrp_node_cdd_seq_set(struct onrp_node *n, uint8_t seq);

/* ---- The broadcast window (<onrp/mac/win.h>) ----------------------------------- */

/* The sink: its cell's window open for every child (members NULL) or the
 * ones named, closed again; a router's follows its parent's. A stream of
 * SDUs for it: one into the window, each once per hop, not confirmed
 * (a handle > 0 for the sent hook; -EAGAIN not open, -ENOBUFS four wait,
 * -EMSGSIZE over onrp_node_win_max()). Any node: the windows' state. A
 * message of an app to all does not use it: onrp_sink_broadcast(). */
int onrp_node_win_open(struct onrp_node *n, const uint32_t *members, size_t count);
int onrp_node_win_close(struct onrp_node *n);
int onrp_node_win_status(struct onrp_node *n, struct onrp_mac_win_status *st);
int onrp_node_win_send(struct onrp_node *n, uint16_t ep, const void *data, size_t len);
size_t onrp_node_win_max(struct onrp_node *n, uint16_t ep);

/* ---- Node to node (<onrp/node_peer.h>) ---------------------------------------- */

/* Its counters as one line of text (`mac status`): the length
 * snprintf() gives. */
int onrp_node_peer_format(const struct onrp_node *n, char *buf, size_t cap);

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
