// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: a message to all (rule M1: forwarded once per child). The sink
 * hands it to each of its children in that child's own link, hop by hop
 * (routing type 101), as every message to a neighbour: confirmed by the
 * link, held for a child that sleeps. Each node gives it to its app and
 * hands it on to its own children. Part of <onrp/node.h>; the call is
 * onrp_sink_broadcast() (<onrp/sink.h>), the code src/node/node_all.c.
 *
 * Its PDU on ONRP_CVG_EP_ALL (impl.): version 0 (1 octet), the app's
 * endpoint (2), the sink's number of the message (2), the hops it took (1),
 * the payload. Numbers big-endian.
 */

#ifndef ONRP_NODE_ALL_H_
#define ONRP_NODE_ALL_H_

#include <stdbool.h>
#include <stdint.h>

#define ONRP_NODE_ALL_MAX  200U /* a message to all, octets */
#define ONRP_NODE_ALL_HDR  6U
#define ONRP_NODE_ALL_HELD 2U   /* messages a node holds for its children */
#define ONRP_NODE_ALL_KIDS 32U  /* as ONRP_MAC_CHILD_MAX */
#define ONRP_NODE_ALL_WAY  8U   /* copies on their way to a child */
#define ONRP_NODE_ALL_SEEN 8U   /* numbers remembered: a second copy is dropped */
/* A child not reached this long after the message came misses it (as
 * dlc.tx_discard_ms' upper end, impl.). */
#define ONRP_NODE_ALL_LIFE_MS 60000U

struct onrp_node_all_msg {
	bool used;
	bool failed;        /* a child did not take it */
	uint8_t got;        /* children that took it */
	uint8_t hops;
	uint8_t len;
	uint8_t n_owed;
	uint16_t ep;
	uint16_t seq;
	int handle;         /* the sink: its app's handle */
	uint64_t until_ms;
	uint32_t owed[ONRP_NODE_ALL_KIDS]; /* children still to be given it */
	uint8_t data[ONRP_NODE_ALL_MAX];
};

struct onrp_node_all {
	struct onrp_node_all_msg msg[ONRP_NODE_ALL_HELD];
	struct {
		uint32_t child;
		int handle;  /* the data service's */
		uint8_t msg; /* its index; ONRP_NODE_ALL_HELD: that message is gone */
	} way[ONRP_NODE_ALL_WAY];
	uint8_t n_way;
	bool seeded;
	uint16_t seq;        /* the sink: the last number given */
	uint16_t seen[ONRP_NODE_ALL_SEEN];
	uint8_t n_seen, seen_at;
	uint32_t in, dup, out, lost, dropped; /* taken, copies, handed on, not reached, pushed out */
};

#endif /* ONRP_NODE_ALL_H_ */
