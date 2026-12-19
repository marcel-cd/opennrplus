// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The node's files among themselves: not an API. */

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
/* A service's endpoint is one of the node's, whatever the app declared:
 * added while the node does not run (the data service starts anew). */
void node_svc_ep(struct onrp_node *n, uint16_t ep);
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
/* A message to a neighbour, its parent or a child (-EAGAIN: no link to it
 * now); its children that have joined (up to max into ids), -ENODEV
 * without a cell. */
int node_svc_send(struct onrp_node *n, uint32_t peer, uint16_t ep, const uint8_t *pdu, size_t len);
int node_svc_children(struct onrp_node *n, uint32_t *ids, int max);
/* node_all.c: a message to all (<onrp/node_all.h>). One came on its
 * endpoint; a copy of one is done (true: it was one); a child came or
 * went; what is owed now, and when next (ms, 0 none); all forgotten. */
/* Its app's endpoint for a message to all: 0, -ENOENT not declared. One
 * held for its children, owed to each (NULL: it has none). The sink: the
 * next number for one. */
int node_all_ep(const struct onrp_node *n, uint16_t ep);
uint16_t node_all_next(struct onrp_node *n);
struct onrp_node_all_msg *node_all_hold(struct onrp_node *n, uint16_t ep, uint16_t seq,
					uint8_t hops, const uint8_t *data, size_t len);
void node_all_rx(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_net_rx *rx);
bool node_all_sent(struct onrp_node *n, int handle, bool delivered);
void node_all_child(struct onrp_node *n, uint32_t child, bool came);
uint64_t node_all_poll(struct onrp_node *n, uint64_t now);
void node_all_reset(struct onrp_node *n);
/* node_peer.c, node_peer_sink.c: a message node to node
 * (<onrp/node_peer.h>). A member's to another node (onrp_node_send()'s
 * checks and handle); one came on its endpoints; a message of ours is done
 * (true: it was the stack's, the app hears later or never); what is due
 * now and when next (ms, 0 none); all forgotten. The sink: its turn, its
 * own messages done, what is due. Big-endian octets. */
int node_peer_send(struct onrp_node *n, uint32_t to, uint16_t ep, uint8_t qos, const uint8_t *data,
		   size_t len);
void node_peer_rx(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_net_rx *rx);
bool node_peer_sent(struct onrp_node *n, int handle, bool delivered);
uint64_t node_peer_poll(struct onrp_node *n, uint64_t now);
void node_peer_reset(struct onrp_node *n);
void node_peer_turn(struct onrp_node *n, const struct onrp_net_rx *rx);
bool node_peer_sink_sent(struct onrp_node *n, int handle, bool delivered);
/* The sink: a place for the word to `to` on its message `num`, and the
 * word sent (0; -ENOBUFS no place). */
int node_peer_word(struct onrp_node *n, uint32_t to, uint16_t num, bool delivered);
uint64_t node_peer_sink_poll(struct onrp_node *n);
uint16_t node_peer_get16(const uint8_t *p);
uint32_t node_peer_get32(const uint8_t *p);
void node_peer_put32(uint8_t *p, uint32_t v);
/* Its FT's buffers and fill for the update's transfer TBs. */
void node_svc_xfer(struct onrp_node *n, struct onrp_mac *ft);
/* node_cfg.c: the network's settings from the CDD item (ONRP_CVG_EP_CFG):
 * 1 running and kept, 0 nothing to do (the same version, one refused
 * before, the item gone, the sink), < 0 refused (*why). */
int node_cfg_take(struct onrp_node *n, const uint8_t *data, size_t len, const char **why);
/* node_pass.c: the update's pass in the port (any FT's own window). */
struct onrp_ota_port;
void node_pass_port(struct onrp_ota_port *op);

#endif /* ONRP_NODE_PRIV_H_ */
