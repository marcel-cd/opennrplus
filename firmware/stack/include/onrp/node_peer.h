// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: a message from one node to another (rule D2), over the tree.
 * The gateway's radio, the sink, turns it round. On the way up it is
 * addressed as everything up a tree is, to the backend address (TS 103
 * 636-5 5.2.8.2); the sink takes it, finds the other node's address in
 * front and sends it down as its own downlink (5.2.8.3, D1's path). It
 * never leaves the radio: no gateway host, no cloud. The standard has no
 * routing type for this turn; doing it in the sink is ours (impl.). A
 * destination the sink has no path to, while other gateways are reached
 * (onrp_sink_other_gateways_set()), goes to the sink's app instead, for
 * the gateway host and the cloud to hand on; the sink that has it sends
 * it down (onrp_sink_send_from()), the first one tells the sender
 * (onrp_sink_tell()). Part of <onrp/node.h>; the call is onrp_node_send()
 * with the other node's Long RD ID, the code src/node/node_peer.c (a
 * member) and node_peer_sink.c, node_peer_far.c (the sink).
 *
 * Its PDUs on ONRP_CVG_EP_PEER, with QoS 1 on ONRP_CVG_EP_PEER_Q1 (impl.),
 * numbers big-endian:
 *  - to (a member to the sink): 0, the destination's Long RD ID (4; the
 *    broadcast address: to all, sent on as <onrp/node_all.h>'s), the
 *    app's endpoint (2), the sender's number of the message (2), the
 *    payload;
 *  - from (the sink to the destination): 1, the sender's Long RD ID (4),
 *    the app's endpoint (2), the hops (1) and the delay in ms (4;
 *    0xFFFFFFFF unknown) of the way up, the payload;
 *  - result (the sink to the sender, QoS 1 only): 2, the sender's number
 *    (2), 1 delivered or 0 not.
 */

#ifndef ONRP_NODE_PEER_H_
#define ONRP_NODE_PEER_H_

#include <stdbool.h>
#include <stdint.h>

#define ONRP_NODE_PEER_TO      0U
#define ONRP_NODE_PEER_FROM    1U
#define ONRP_NODE_PEER_RESULT  2U
#define ONRP_NODE_PEER_TO_HDR   9U
#define ONRP_NODE_PEER_FROM_HDR 12U
#define ONRP_NODE_PEER_RESULT_LEN 4U
/* The longest message from one node to another, octets: the data
 * service's longest (ONRP_NET_TX_MAX, 1500) less the way down's header. */
#define ONRP_NODE_PEER_MAX     1488U
/* A member: its QoS 1 messages to other nodes at once, each until the
 * sink's word. */
#define ONRP_NODE_PEER_WAIT    4U
/* The sink: messages it turned, on their way down or its word to the
 * sender on its way (impl.); one more is not taken. */
#define ONRP_NODE_PEER_WAY     8U
/* A member waits for the sink's word the message's life (cvg.arq_life_ms,
 * the whole way's) and this from its send: the word's own way (impl.). */
#define ONRP_NODE_PEER_GRACE_MS 60000U

struct onrp_node_peer {
	struct {
		int handle;        /* the app's; 0: free */
		uint16_t num;      /* ours, in the message */
		bool up;           /* the way up confirmed: the sink's word awaited */
		uint64_t until_ms; /* ... until then at the latest */
	} wait[ONRP_NODE_PEER_WAIT];
	struct {
		uint32_t from;     /* the sender; 0: free */
		int handle;        /* the way down's, then the word's; 0: the word to go */
		uint16_t num;      /* the sender's number */
		bool q1;           /* the sender waits for the word */
		bool word;         /* the way down is done: the word is due */
		bool ok;           /* ... delivered */
	} way[ONRP_NODE_PEER_WAY];
	uint16_t num;          /* a member: the last number given */
	bool others;           /* the sink: other gateways reached, through its app */
	/* Sent; received; turned (the sink); handed to the sink's app for
	 * another gateway; sent down from another gateway; not taken (the
	 * sink full, a message to the sink itself or to nobody, an endpoint
	 * the app does not have, a PDU it does not know); no word in time. */
	uint32_t out, in, turned, away, far, refused, late;
};

#endif /* ONRP_NODE_PEER_H_ */
