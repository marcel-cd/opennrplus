// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_data — the gateway radio as the sink of the DLC routing service and
 * the backend side of the CVG (<onrp/net.h>, doc/stack/dlc.org):
 *
 *  - Uplink: data from a child addressed to the backend on an endpoint
 *    the host handles (application, CoJP, CoJP management, CoJP relay)
 *    goes to the host as an `M` frame — EUI-64 (fleet table, else the
 *    pseudo EUI-64), endpoint, payload (doc/gateway/host-link.org).
 *    Anything else is dropped and counted (`mac status`).
 *  - Downlink: a `D` frame from the host, or `mac send` on the shell,
 *    goes to the child by Long RD ID through DLC + CVG, in CVG segments
 *    when longer than one DL carries (173 octets of application payload
 *    at MCS3 with 4-subslot parts); up to 256 octets.
 * The MAC side (PHY event thread, MAC lock held) only queues; the host
 * link is served from the tybus thread and the system work queue.
 */

#ifndef GW_DATA_H_
#define GW_DATA_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/net.h>
#include <onrp/node.h>

/* The endpoints the host handles (the node serves them). */
extern const uint16_t gw_data_eps[];
extern const uint8_t gw_data_n_eps;

/* Register with the link (before the host's first `D`). */
void gw_data_init(void);

/* The FT runs: the payload limits logged. */
void gw_data_started(void);

/* The node's hooks (its thread): a message from a child, to the host as
 * an `M` frame; the result of a downlink. */
void gw_data_on_msg(const struct onrp_node_msg *msg);
void gw_data_on_sent(int handle, bool delivered);

/* A message to a node with the host's reference (gw_data_ref.c):
 * gw_ref_pending(): it is with the node under `handle`, its word is
 * owed; gw_ref_sent(): the node's word on a handle (any of its
 * messages); gw_ref_result(): told at once (refused); gw_ref_flush(): the
 * `R` frames owed, to the host (tybus thread). gw_data_kick() wakes that
 * thread. */
void gw_ref_pending(int handle, uint16_t ref);
void gw_ref_sent(int handle, bool delivered);
void gw_ref_result(uint16_t ref, bool delivered);
void gw_ref_flush(void);
void gw_data_kick(void);
/* Messages between nodes under different gateways (gw_peer.c): the
 * host's frames' handlers set; at every start the sink told whether other
 * gateways are reached; one to a node under another gateway to the host
 * as `N`, and the `W` frames owed (tybus thread); the node's word on a
 * handle (true: one of these, told with `W`). */
void gw_peer_init(void);
void gw_peer_started(void);
int gw_peer_up(const struct onrp_node_msg *msg);
void gw_peer_flush(void);
bool gw_peer_sent(int handle, bool delivered);

/* A payload to a child on endpoint `ep`, in CVG segments if longer than
 * one DL. pledge: it is meant for a join link without MAC security (a
 * `P` frame), else for a secured one (`D`). Our handle (>= 1), or
 * -EAGAIN MAC down / no such child, -EPERM the child's link is not of
 * that kind, or not the CoJP endpoint over a join link, -EMSGSIZE longer
 * than *max (the reassembly limit), -ENOBUFS too many waiting, or
 * another negative errno. qos: ONRP_NODE_QOS_1 on the application's
 * endpoint only (-ENOTSUP). */
int gw_data_send(uint32_t long_id, uint16_t ep, enum onrp_node_qos qos, const uint8_t *data,
		 size_t len, bool pledge, size_t *max);
/* The child is a pledge on a join link. */
bool gw_data_is_pledge(uint32_t long_id);

/* The DLC / CVG counters. */
void gw_data_stats(struct onrp_net_stats *out);

#endif /* GW_DATA_H_ */
