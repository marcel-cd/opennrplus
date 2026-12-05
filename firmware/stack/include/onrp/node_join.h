// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Joining a network (CONFIG_ONRP_NODE_JOIN, plan 4.5n; rules J1, J2, K1;
 * doc/developer/node.org, doc/join/protocol.org). A member without the
 * network's keys joins as a pledge: on a join link to an FT that announces
 * joining — its own network if it is a member already, else any, the
 * strongest first, one that refuses it skipped — EDHOC and CoJP with the
 * network's join server, then the Join Response's MAC keys, Network ID
 * and Long RD ID taken and stored, the network's join key pinned, and the
 * node a member again, secured. A member also takes the join server's
 * later key changes (the Parameter Update, plan 5.5).
 *
 * The join runs on its own thread (P-256 takes its time), never in the
 * radio's; the node's before_join hook may decline a join, its joined
 * hook tells how one ended. What it keeps: "join/net" (the membership),
 * "join/osc" (the join's OSCORE context) in Zephyr's settings; the keys
 * in the node's "mac/keys". At init a member takes its stored IDs.
 */

#ifndef ONRP_NODE_JOIN_H_
#define ONRP_NODE_JOIN_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/node.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_node_join_info {
	bool joined;             /* a member: the membership stored */
	bool running;            /* a join runs */
	bool searching;          /* ... not associated yet */
	uint32_t search_left_s;  /* until join.search_s ends it */
	uint8_t excluded;        /* networks that refused it, this join */
	uint8_t state;           /* enum onrp_pledge_state (<onrp/join/pledge.h>) */
	int err;
	uint32_t network_id;     /* joined */
	uint32_t long_rd_id;
	uint32_t report_interval_s; /* the Join Response's (C1); 0: none given */
	char net_fp[33];         /* the pinned join key's fingerprint */
	size_t stack_unused;     /* of the join thread */
};

/* Join now (the before_join hook first): -EALREADY one runs, -ECANCELED
 * the hook declined, -EINVAL not a member. Its end: the joined hook. */
int onrp_node_join(struct onrp_node *n);
/* End a running join; the node as it was before. */
void onrp_node_join_stop(struct onrp_node *n);
/* Leave the network: membership, keys and the pinned key forgotten, the
 * temporary Long RD ID and the build's Network ID again. -EBUSY a join
 * runs. */
int onrp_node_leave(struct onrp_node *n);
void onrp_node_join_info(struct onrp_node *n, struct onrp_node_join_info *out);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_JOIN_H_ */
