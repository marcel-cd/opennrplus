// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Joining a network (CONFIG_ONRP_NODE_JOIN; rules J1, J2, K1;
 * doc/node/guide.org, doc/join/protocol.org). A member without the
 * network's keys joins as a pledge: on a join link to an FT that announces
 * joining — its own network if it is a member already, else any, the
 * strongest first, one that refuses it skipped — EDHOC and CoJP with the
 * network's join server, then the Join Response's MAC keys, Network ID
 * and Long RD ID taken and stored, the network's join key pinned, and the
 * node a member again, secured. A member also takes the join server's
 * later key changes (the Parameter Update).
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
#include <onrp/node_id.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @name Joining */

/**
 * Where the node's join stands and what joining gave it: filled by
 * `onrp_node_join_info()`. For a shell command or a display; the app
 * needs none of it to get into a network.
 */
struct onrp_node_join_info {
	/** The device has joined a network: its keys and IDs are in flash. Survives a restart. */
	bool joined;
	bool running;            /**< A join runs now. */
	bool searching;          /**< A join runs and has found no parent that lets devices in yet. */
	uint32_t search_left_s;  /**< Seconds until that search gives up. */
	/**
	 * A started device without a network, between two joins: seconds until
	 * it tries again by itself. 0: a join runs, or none is planned.
	 */
	uint32_t retry_in_s;
	uint8_t excluded;        /**< Networks that refused the device during this join. */
	uint8_t state;           /**< The join's step (`enum onrp_pledge_state`, `<onrp/join/pledge.h>`). */
	/** How the last join ended: 0, or a negative errno as in the `joined` hook. */
	int error;
	uint32_t network_id;     /**< Joined: its network's ID. Else 0. */
	uint32_t long_id;        /**< Joined: the Long RD ID the network gave it. Else 0. */
	/** Joined: how often the network asks the app to report, in seconds; 0: it did not say. */
	uint32_t report_interval_s;
	/** Joined: the fingerprint of the network's join key, 32 hex digits. The cloud shows the same. */
	char network_fingerprint[ONRP_NODE_FINGERPRINT_STR_LEN];
	size_t stack_unused;     /**< Bytes of the join thread's stack never used, for tuning it. */
};

/**
 * Joins a network now. Most apps never call this: `onrp_node_start()`
 * joins a device that has no network, by itself and again until it has
 * one. Call it for a join at once, without the pause between the node's
 * own tries (a button), or to let a device that has a network join it
 * anew. The call returns at once; the join runs on a thread of its own
 * and the `joined` hook tells how it ended.
 *
 * The node looks for a parent that lets devices in: a network does that
 * only while someone has opened joining at its gateway (its button, or
 * the cloud's Add nodes page). It then proves its key pair to the
 * network's join server and gets the network's keys, the network's ID
 * and its Long RD ID. It keeps them in flash and starts as a node of that
 * network by itself.
 *
 * A device without a network takes any network that lets it in, the
 * strongest first; one that has joined before looks for its own only.
 * The search gives up after 3 minutes (the setting `join.search_s`).
 * While the join runs, the app's messages are refused (`-EAGAIN`) and a
 * QoS 1 message that waited is given up.
 *
 * @param node The node, set up with `onrp_node_init()`. It need not be
 *           started; a node that runs is stopped for the join.
 * @return 0 when the join started, else a negative errno.
 * @retval -EALREADY   A join runs already.
 * @retval -ECANCELED  The `before_join` hook refused.
 * @retval -EINVAL     `node` is NULL, not set up, or the sink.
 */
int onrp_node_join(struct onrp_node *node);

/**
 * Ends a running join, and the node's own tries to join. The `joined`
 * hook reports `-ECANCELED` for a join that ran, and the node goes on as
 * it was before: a node of its network if it had one, else stopped until
 * `onrp_node_start()` or `onrp_node_join()`.
 *
 * @param node The node.
 */
void onrp_node_join_stop(struct onrp_node *node);

/**
 * Leaves the network: the node stops and forgets what joining gave it
 * (the network's keys, the network's ID, its Long RD ID), in flash too.
 * It is a new device again and stays stopped; `onrp_node_start()` joins
 * anew, this network or another. Its identity, the key pair, stays.
 *
 * @param node The node.
 * @return 0 when it left, also when it had no network; else a negative
 *         errno of the flash.
 * @retval -EBUSY   A join runs: end it first (`onrp_node_join_stop()`).
 * @retval -EINVAL  `node` is NULL or not set up.
 */
int onrp_node_leave(struct onrp_node *node);

/**
 * Reads where the join stands and whether the device has a network.
 * Callable at any time after `onrp_node_init()`.
 *
 * @param node The node.
 * @param info Where the join's state is written. Must not be NULL.
 */
void onrp_node_join_info(struct onrp_node *node, struct onrp_node_join_info *info);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_JOIN_H_ */
