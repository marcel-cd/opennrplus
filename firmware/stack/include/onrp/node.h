// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: one object for the network on a device. This header is what an
 * app on a node uses: doc/node/guide.org, the API doc/node/api.org, which
 * is made from the comments in the form "slash, two stars" here (make -C
 * doc api) — no plan numbers or rule IDs in those.
 *
 * Beside it: joining <onrp/node_join.h>, the device's identity
 * <onrp/node_id.h>, the node on Zephyr <onrp/node_zephyr.h>. What only a
 * gateway's radio uses is <onrp/sink.h>; what the stack's own firmwares,
 * environments and tests use is <onrp/node_adv.h>.
 *
 * The core is plain C: it holds the MAC instances, the radio multiplexer
 * of a node that may route and the data service, keeps their state across
 * restarts and calls the app's hooks. An environment runs it — the
 * simulator's (<onrp/sim/node_env.h>) or Zephyr's (<onrp/node_zephyr.h>).
 */

#ifndef ONRP_NODE_H_
#define ONRP_NODE_H_

#include <onrp/node_all.h>
#include <onrp/node_cfg.h>
#include <onrp/node_peer.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The stack's own endpoints, served on every node beside the app's: CDD's
 * two, the update's and its report's, the one of a message to all, the
 * two of a message node to node, and the one of a service (the join's,
 * <onrp/node_env.h>), the node's own messages' two (<onrp/cvg/ep.h>;
 * doc/stack/cdd.org, update.org). */
#define ONRP_NODE_EP_STACK 10U

/* MAC instances a node holds: two and the radio multiplexer for a node
 * that may route (CONFIG_ONRP_NODE_ROUTING: the simulator's tests and the
 * nRF91), else one — a sink's FT or a member's PT. */
#if defined(CONFIG_ONRP_NODE_ROUTING)
#define ONRP_NODE_MACS 2U
#else
#define ONRP_NODE_MACS 1U
#endif

/* The memory of the roles its instances take (onrp_mac_mem_set()): a
 * cell's (about 36 KB with 32 children) only in a node that may route or
 * be a sink (CONFIG_ONRP_NODE_SINK); a parent's search and link (about
 * 5 KB) in every one that may be a member. */
#if defined(CONFIG_ONRP_NODE_ROUTING) || defined(CONFIG_ONRP_NODE_SINK)
#define ONRP_NODE_CELL 1
#else
#define ONRP_NODE_CELL 0
#endif
#if defined(CONFIG_ONRP_NODE_ROUTING) || !defined(CONFIG_ONRP_NODE_SINK)
#define ONRP_NODE_MEMBER 1
#else
#define ONRP_NODE_MEMBER 0
#endif

#include <onrp/node_env.h>

/**
 * The node: one object for the network on a device. Define one (static)
 * and give it to every function.
 *
 * @opaque Its fields are the node's own: read them through the functions.
 */
struct onrp_node {
	struct onrp_node_cfg cfg;
	struct onrp_node_env env;
	struct onrp_mac_cfg settings;
	/* The data service's: the app's, each with the number its QoS 1
	 * messages travel under (rule Q1), and the stack's. */
	struct onrp_net_ep eps[2U * ONRP_NODE_ENDPOINTS_MAX + ONRP_NODE_EP_STACK];
	uint8_t n_eps;
	uint64_t arq_due;    /* QoS 1's next time (µs, 0 none) */
	uint64_t wake;       /* the wake-up asked of the MAC (its ticks, 0 none) */
	bool svc_busy;       /* CDD and the update run (no re-entry) */
	uint32_t parent_id;  /* a member's parent while linked, 0 none */
	struct onrp_cdd cdd; /* configuration data (doc/stack/cdd.org) */
	uint32_t cfg_refused; /* the settings version refused from the CDD, 0 none (node_cfg.c) */
	uint8_t unanswered;   /* a member: parents that answered none of its requests, in a row */
	struct onrp_ota ota; /* the update (doc/stack/update.org) */
	struct onrp_node_all all; /* messages to all (<onrp/node_all.h>) */
	struct onrp_node_peer peer; /* messages node to node (<onrp/node_peer.h>) */
	struct onrp_mac mac[ONRP_NODE_MACS];
#if ONRP_NODE_CELL
	struct onrp_mac_ft_state cell; /* the FT's: a sink's or a router's */
#endif
#if ONRP_NODE_MEMBER
	struct onrp_mac_pt_state link; /* the PT's: a member's */
#endif
	struct onrp_mac *pt; /* a member's: mac[0]; else NULL */
	struct onrp_mac *ft; /* a sink's: mac[0]; a router's: mac[1]; else NULL */
#if ONRP_NODE_MACS > 1
	struct onrp_phy_mux mux;
#endif
	struct onrp_net net;
	bool attached;
	bool running;
	bool linked;  /* a member: associated */
	bool pledge;  /* this (or the last) start was a pledge's */
	uint8_t own_cost;
	uint32_t routed_for; /* a node its cell routed for, kept (onrp_mac_routed_for()) */
	uint32_t ignore_ft; /* development: onrp_node_ignore_parent() */
	const struct onrp_node_svc *svc; /* the stack's own service (the join) */
	/* MAC keys by Key Index (S1, K2): up to two pairs, one seals. */
	struct {
		bool valid;
		uint8_t index;
		uint8_t cipher[16];
		uint8_t integrity[16];
	} key[2];
	int8_t seal;  /* the slot that seals, -1 none */
	/* Its FT's TBs of the update's transfer slot (<onrp/mac/xfer.h>). */
	uint8_t xtb[2U * ONRP_MAC_XFER_TB_MAX];
};


/** @name Start and stop */

/**
 * Brings the node into its network: the one call an app needs after
 * `onrp_node_init()`. It returns at once; the rest happens in the
 * background.
 *
 * A device that has joined a network before uses what it kept in flash
 * (the network's keys, its Long RD ID, the network's settings) and looks
 * for a parent. The `link` hook reports `ONRP_NODE_LINK_SEARCHING`, then
 * `ONRP_NODE_LINK_UP` once messages go.
 *
 * A device without a network joins one first, by itself (as
 * `onrp_node_join()`, with `CONFIG_ONRP_NODE_JOIN`): it takes a network
 * that lets devices in, and the `joined` hook tells how each join ended.
 * After a join that found none it tries again after a pause, until it
 * has a network or `onrp_node_stop()`: 5 s, so it is in within half a
 * minute after someone opened joining. A device that saves power
 * (`power_constrained`) pauses 30 s, then twice as long each time, up to
 * 10 minutes (`CONFIG_ONRP_NODE_JOIN_PAUSE_MAX_S`). The `before_join`
 * hook is asked before every try, in the system work queue's thread for
 * the node's own; a try it refuses is made again after the pause. Once joined, the node goes on as above.
 *
 * @param node The node, set up with `onrp_node_init()`.
 * @return 0 when it runs or, without a network, joins one; else a
 *         negative errno. Any other than the ones below is the radio's.
 * @retval -EALREADY   The node runs already, or tries to join already.
 * @retval -ECANCELED  The `before_start` hook refused.
 * @retval -EINVAL     `node` is NULL or not set up.
 */
int onrp_node_start(struct onrp_node *node);

/**
 * Stops the node: the radio goes quiet, no message goes or arrives. The
 * `link` hook reports `ONRP_NODE_LINK_OFF`. A device without a network
 * stops trying to join; a join that runs ends (`joined` hook:
 * `-ECANCELED`). What the node keeps in flash stays, so
 * `onrp_node_start()` brings it back into its network. A message that
 * still waits goes out after the next start, if it is not too old by
 * then.
 *
 * @param node The node.
 * @return 0 when stopped, else a negative errno.
 * @retval -EALREADY   The node neither runs nor tries to join.
 * @retval -ECANCELED  The `before_stop` hook refused.
 * @retval -EINVAL     `node` is NULL or not set up.
 */
int onrp_node_stop(struct onrp_node *node);

/**
 * Reads what the node is doing now: whether it runs, has its link or is
 * joining, its own Long RD ID, its parent. For a shell command or a
 * report; to act on a change use the `link` hook instead of asking again
 * and again.
 *
 * @param node The node.
 * @param status Where the status is written. Must not be NULL.
 * @return 0, or `-EINVAL` when `node` or `status` is NULL or the node is not set
 *         up.
 */
int onrp_node_status(struct onrp_node *node, struct onrp_node_status *status);

/** @name Messages */

/**
 * Sends a message to the app's backend, to another node or to all nodes.
 * The call returns at once with a handle; the `sent` hook tells later what
 * became of the message:
 *
 * - With `ONRP_NODE_QOS_0`: delivered when the parent took it. Not
 *   delivered when that did not happen within 60 s (the setting
 *   `dlc.tx_discard_ms`).
 * - With `ONRP_NODE_QOS_1`: delivered when the gateway confirmed it; a
 *   message to another node, when that node confirmed it. Not delivered
 *   when that did not happen within 5 minutes (`cvg.arq_life_ms`), or
 *   when a join started meanwhile.
 *
 * A message to another node goes up to the gateway's radio, which sends
 * it down to that node: the hops up and the hops down, each waiting for
 * its link's turn. Its 5 minutes count for the whole way. The other
 * node's app gets it as from this node's Long RD ID (`from` in
 * `struct onrp_node_msg`), on the same endpoint: both apps must have it.
 * A node without it drops the message; with QoS 1 it counts as
 * delivered, the node took it. A node under another gateway of the
 * network is reached through the gateways' cloud: from this gateway's
 * host to the cloud, to the gateway that heard that node last, down to
 * it; held while a cloud or a gateway is out of reach, as long as its 5
 * minutes last. Without a cloud only the nodes under this gateway are
 * reached.
 *
 * A message to all (`ONRP_NODE_BROADCAST`) goes up to the gateway's radio
 * too, which hands it to every node under it, hop by hop. Each app with
 * the endpoint gets it once, `broadcast` set, as from this node; this
 * node does not get it back. QoS 0 only: nobody reports that they have
 * it. A node asleep gets it when it wakes, if within 60 s of its parent
 * having it. The gateway's radio holds two messages to all at a time; a
 * third that comes meanwhile goes no further.
 *
 * A node has four buffers for messages of up to 256 bytes and one for a
 * longer message (`CONFIG_ONRP_NET_TX_BUFS`, `CONFIG_ONRP_NET_TX_LONG_BUFS`);
 * a message stays in its buffer until `sent` reports it.
 *
 * @param node  The node, set up with `onrp_node_init()`.
 * @param to    Where the message goes. `ONRP_NODE_BACKEND`: to the
 *              app's backend; the node needs no address of the gateway,
 *              the network finds the way. Or another node's Long RD ID
 *              (its `long_id` in `onrp_node_status()`, kept when it joins
 *              again): to that node's app. `ONRP_NODE_BROADCAST`: to
 *              the apps of all the nodes under the same gateway. The
 *              node itself and 0 return `-EINVAL`.
 * @param endpoint The endpoint the message travels on: for most apps
 *              `ONRP_NODE_ENDPOINT_APP`, which every app has. An app that
 *              declared endpoints of its own (`endpoints` in
 *              `struct onrp_node_cfg`) names one of those; another one
 *              returns `-ENOENT`.
 * @param qos   How sure this message is, chosen for each message:
 *              `ONRP_NODE_QOS_0`: best effort. `ONRP_NODE_QOS_1`:
 *              confirmed by the gateway, repeated until then.
 * @param data  The message to send: any bytes, in the app's own format.
 *              It is copied before the call returns. NULL only with
 *              `len` 0.
 * @param len   The length of the message in bytes, at most 1500; to
 *              another node at most 1488 (`ONRP_NODE_PEER_MAX`), to all
 *              at most 200 (`ONRP_NODE_ALL_MAX`). A
 *              message longer than 256 bytes is sent in several radio
 *              blocks and uses the one long buffer.
 * @return A handle, 1 or higher: the `sent` hook names it. Every message
 *         taken gets the next number (after 2147483647, 1 again), so a
 *         handle names one message while it waits. A negative errno
 *         when the message was not taken; no `sent` follows then.
 * @retval -EAGAIN    QoS 0: the node has no link now. Send again when
 *                    the `link` hook reports `ONRP_NODE_LINK_UP`. QoS 1
 *                    is taken without a link and waits for it, its 5
 *                    minutes running. Either: the node is joining.
 * @retval -EINVAL    `to` is the node itself or 0, `ONRP_NODE_BROADCAST`
 *                    with QoS 1 (send it with QoS 0), `data` is NULL
 *                    with a `len`, or the node is not set up.
 * @retval -ENOENT    `endpoint` is not one of the app's endpoints.
 * @retval -ENOTSUP   QoS 1 on one of OpenNR+'s own endpoints that has
 *                    none.
 * @retval -EMSGSIZE  Longer than 1500 bytes; to another node, than 1488;
 *                    to all, than 200.
 * @retval -ENOBUFS   No buffer is free: too many messages wait. Send
 *                    again after the next `sent`. To other nodes four
 *                    QoS 1 messages wait for their confirmation at most
 *                    (`ONRP_NODE_PEER_WAIT`).
 * @retval -EPERM     The `before_send` hook refused.
 */
int onrp_node_send(struct onrp_node *node, uint32_t to, uint16_t endpoint, enum onrp_node_qos qos,
		   const void *data, size_t len);

/** @name Power and routing */

/**
 * Tells the parent that this node is power constrained, or no longer. A
 * power-constrained node gets a link that lets it sleep between its
 * turns. Why it is (a battery, say) is the app's to know; the same as
 * `power_constrained` in `struct onrp_node_cfg`, changed later.
 *
 * The parent hears it when the node next associates: after a start, or
 * when it takes a new parent. The link it has now stays as it is. Its
 * next search (a lost parent) pauses, or not, at once.
 *
 * @param node The node.
 * @param constrained True: the node is power constrained. False: it is not.
 * @return 0, or `-EINVAL` when `node` is NULL or the sink.
 */
int onrp_node_power_constrained_set(struct onrp_node *node, bool constrained);

/**
 * Sets what routing through this node costs, for a node that may route.
 * The cost is added to the cost of its own path to the sink; the other
 * nodes pick the parent with the lowest. Raise it on a device that should
 * route only when no other can, for example while its supply is weak. The
 * node keeps the value across restarts.
 *
 * @param node  The node.
 * @param cost  0 (the default): nothing added. A good link costs 8, so 8
 *              makes this node look one hop farther away, 16 two. 255: it
 *              never routes.
 * @return 0, or `-EINVAL` when `node` is NULL or the sink.
 */
int onrp_node_route_cost_set(struct onrp_node *node, uint8_t cost);

/** For onrp_node_ignore_parent(): no gateway is taken as the parent, however
 * many the node hears. The broadcast Long RD ID (TS 103 636-4 4.2.3.2),
 * which no device has. */
#define ONRP_NODE_IGNORE_GATEWAYS 0xFFFFFFFFU

/**
 * For tests: names one parent the node never takes. On a desk every board
 * hears every other and all take a gateway as their parent; with the
 * gateways ignored, a node has to go through a router. It counts from the
 * node's next choice of a parent (its start, a lost parent): a parent it
 * has now is kept. Not kept across a restart.
 *
 * @param node     The node.
 * @param parent_long_id The Long RD ID of the parent to ignore, as the cloud's
 *                 Mesh page or that device's `onrp_node_status()` shows
 *                 it; `ONRP_NODE_IGNORE_GATEWAYS`: every gateway (a
 *                 network with several). 0: none is ignored. An ID no
 *                 device has changes nothing.
 * @return 0, or `-EINVAL` when `node` is NULL or the sink.
 */
int onrp_node_ignore_parent(struct onrp_node *node, uint32_t parent_long_id);

/** @name Configuration data and the update */

/**
 * Reads an item of the network's configuration data: bytes the sink
 * gives every node, kept by each. The `config_data` hook tells when an
 * item came or changed. Today the only item is the stack's own, the
 * update's control on `ONRP_CVG_EP_OTA`; an app has no item of its own
 * yet.
 *
 * @param node The node.
 * @param endpoint The endpoint that names the item.
 * @param buf  Where the item is copied to. NULL only with `buf_size` 0.
 * @param buf_size The room at `buf` in bytes; an item has at most 255.
 * @param number Set to the number of the data the node holds, 1 to 255: it
 *             is another one after every change. 0: the node holds no
 *             data. May be NULL.
 * @return The item's length in bytes, or a negative errno.
 * @retval -ENOENT   The node holds no item on `endpoint`.
 * @retval -ENOBUFS  `buf_size` is smaller than the item.
 * @retval -EINVAL   `node` is NULL or not set up, or `buf` is NULL with a
 *                   `buf_size`.
 */
int onrp_node_config_data_get(struct onrp_node *node, uint16_t endpoint, void *buf,
			      size_t buf_size, uint8_t *number);

/**
 * Reads where the software update stands on this node: the file the
 * network announces, how much of it the node has, the children it passes
 * it on to. To follow an update as it runs, use the `update` hook.
 *
 * @param node The node.
 * @param status Where the update's state is written, a
 *            `struct onrp_ota_status`. Must not be NULL.
 * @return 0, or `-EINVAL` when `node` or `status` is NULL or the node is not set
 *         up.
 */
int onrp_node_update_status(struct onrp_node *node, struct onrp_ota_status *status);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_H_ */
