// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Joining a network (CONFIG_ONRP_NODE_JOIN, plan 4.5n; rules J1, J2, K1;
 * doc/node/guide.org, doc/join/protocol.org). A member without the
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

/** @name Joining */

/** The state of the node's join and its membership: filled by `onrp_node_join_info()`. */
struct onrp_node_join_info {
	bool joined;             /**< It has joined a network: what the join gave is stored. */
	bool running;            /**< A join runs now. */
	bool searching;          /**< A join runs and has found no parent yet. */
	uint32_t search_left_s;  /**< Seconds until the search gives up (the setting `join.search_s`). */
	uint8_t excluded;        /**< Networks that refused it during this join. */
	uint8_t state;           /**< The join's step (`enum onrp_pledge_state`, `<onrp/join/pledge.h>`). */
	int err;                 /**< How the last join ended: 0, or a negative errno. */
	uint32_t network_id;     /**< Joined: its network. */
	uint32_t long_rd_id;     /**< Joined: the Long RD ID the network gave it. */
	uint32_t report_interval_s; /**< The report interval the join gave it; 0: none. */
	char net_fp[33];         /**< The fingerprint of the network's join key it pinned, as hex. */
	size_t stack_unused;     /**< Octets of the join thread's stack never used. */
};

/**
 * Joins a network now. The node looks for a parent that lets devices in
 * — its own network if it has one, else any, the strongest first —
 * proves its key pair to the network's join server and takes what it gets:
 * the network's keys, the Network ID and its Long RD ID. It stores them and
 * restarts as a node of that network. The join runs on a thread of its
 * own; the `joined` hook tells how it ended.
 *
 * @param n  The node.
 * @return 0 when the join started.
 * @retval -EALREADY   A join runs.
 * @retval -ECANCELED  The `before_join` hook refused.
 * @retval -EINVAL     The sink cannot join.
 */
int onrp_node_join(struct onrp_node *n);

/**
 * Ends a running join; the node goes on as it was before.
 *
 * @param n  The node.
 */
void onrp_node_join_stop(struct onrp_node *n);

/**
 * Leaves the network: the node forgets what the join gave it (its keys,
 * the Network ID, its Long RD ID, the pinned join key) and is a new
 * device again.
 *
 * @param n  The node.
 * @return 0 when it left.
 * @retval -EBUSY  A join runs.
 */
int onrp_node_leave(struct onrp_node *n);

/**
 * Reads the state of the join and of the membership.
 *
 * @param n    The node.
 * @param out  Filled with the state.
 */
void onrp_node_join_info(struct onrp_node *n, struct onrp_node_join_info *out);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_JOIN_H_ */
