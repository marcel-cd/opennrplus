// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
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

#include <onrp/node_types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The stack's own endpoints, served on every node beside the app's: CDD's
 * two and the update's (<onrp/cvg/ep.h>; doc/stack/cdd.org, update.org). */
#define ONRP_NODE_EP_STACK 3U

/* MAC instances a node holds (each about 38 KB): two and the radio
 * multiplexer for a node that may route (CONFIG_ONRP_NODE_ROUTING: the
 * simulator's tests; on the nRF91 with plan 4.5g), else one — a sink's
 * FT or a member's PT. */
#if defined(CONFIG_ONRP_NODE_ROUTING)
#define ONRP_NODE_MACS 2U
#else
#define ONRP_NODE_MACS 1U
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
	/* The data service's: the app's with the QoS 1 ones, the stack's. */
	struct onrp_net_ep eps[ONRP_NODE_EP_MAX + ONRP_NODE_EP_STACK];
	uint8_t n_eps;
	uint64_t arq_due;    /* QoS 1's next time (µs, 0 none) */
	uint64_t wake;       /* the wake-up asked of the MAC (its ticks, 0 none) */
	bool svc_busy;       /* CDD and the update run (no re-entry) */
	uint32_t parent_id;  /* a member's parent while linked, 0 none */
	struct onrp_cdd cdd; /* configuration data (doc/stack/cdd.org) */
	struct onrp_ota ota; /* the update (doc/stack/update.org) */
	struct onrp_mac mac[ONRP_NODE_MACS];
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
	/* Its FT's TBs of the update's transfer slot (7.1c, <onrp/mac/xfer.h>). */
	uint8_t xtb[2U * ONRP_MAC_XFER_TB_MAX];
};


/** @name Start and stop */

/**
 * Starts the node: a node looks for its network and its parent, the sink
 * starts its cell. What the node kept (keys, settings) is used again.
 *
 * @param n  The node.
 * @return 0 when it runs, else the error of the layer below.
 * @retval -EALREADY   It runs already.
 * @retval -ECANCELED  The `before_start` hook refused.
 * @retval -EINVAL     Not set up.
 */
int onrp_node_start(struct onrp_node *n);

/**
 * Stops the node; what it keeps stays for the next start.
 *
 * @param n  The node.
 * @return 0 when stopped.
 * @retval -EALREADY   It does not run.
 * @retval -ECANCELED  The `before_stop` hook refused.
 * @retval -EINVAL     Not set up.
 */
int onrp_node_stop(struct onrp_node *n);

/**
 * Reads what the node is doing now.
 *
 * @param n   The node.
 * @param st  Filled with its status.
 * @return 0, or `-EINVAL`.
 */
int onrp_node_status(struct onrp_node *n, struct onrp_node_status *st);

/** @name Messages */

/**
 * Sends a message. The `sent` hook tells what became of it: with QoS 0
 * that its link took it; with QoS 1 that the far end confirmed it — for a
 * message to the backend that is the sink, the gateway's radio — or that
 * it was not confirmed within `cvg.arq_life_ms`, or a join started.
 *
 * @param n     The node.
 * @param to    `ONRP_NODE_BACKEND`. The sink: a node's Long RD ID.
 * @param ep    One of the endpoints the app declared.
 * @param qos   `ONRP_NODE_QOS_0` or `ONRP_NODE_QOS_1`.
 * @param data  The message's octets; copied.
 * @param len   How many octets, up to 1500.
 * @return A handle (> 0) for the `sent` hook.
 * @retval -EAGAIN    No link now. A QoS 1 message waits for one instead,
 *                    but not while the node joins.
 * @retval -EPERM     The `before_send` hook refused.
 * @retval -EMSGSIZE  Too long.
 * @retval -ENOBUFS   Too many messages wait.
 * @retval -ENOTSUP   QoS 1 on an endpoint declared without `ep_q1`.
 */
int onrp_node_send(struct onrp_node *n, uint32_t to, uint16_t ep, enum onrp_node_qos qos,
		   const void *data, size_t len);

/** @name Power and routing */

/**
 * A node: tells its parent that it is power constrained, or no longer,
 * from its next association. A power-constrained node gets a link that
 * lets it sleep. Why it is (a battery, say) is the app's to know.
 *
 * @param n   The node.
 * @param on  True: power constrained.
 * @return 0, or `-EINVAL`.
 */
int onrp_node_power_constrained_set(struct onrp_node *n, bool on);

/**
 * A node that may route: sets its own cost for routing through it, added
 * to its path's. A higher cost makes other nodes prefer another parent.
 * Kept across restarts.
 *
 * @param n     The node.
 * @param cost  Its own cost.
 * @return 0, or `-EINVAL`.
 */
int onrp_node_route_cost_set(struct onrp_node *n, uint8_t cost);

/**
 * Development: names a parent the node never takes. On a desk every board
 * hears every other; this makes a test with hops possible. Not kept
 * across a restart.
 *
 * @param n        The node.
 * @param long_id  The Long RD ID to ignore; 0: none.
 * @return 0, or `-EINVAL`.
 */
int onrp_node_ignore_parent(struct onrp_node *n, uint32_t long_id);

/** @name Configuration data and the update */

/**
 * Reads an item of the network's configuration data: what the backend
 * gives every node. The `config_data` hook tells when one came or changed.
 *
 * @param n    The node.
 * @param ep   The item's endpoint.
 * @param buf  Where to copy it.
 * @param cap  The room there.
 * @param seq  Set to the data's number, 0: none; may be NULL.
 * @return The item's length.
 * @retval -ENOENT   It holds none.
 * @retval -ENOBUFS  `cap` is too small.
 */
int onrp_node_config_data_get(struct onrp_node *n, uint16_t ep, void *buf, size_t cap, uint8_t *seq);

/**
 * Reads the update's state: the control it heard, the file it has, the
 * children it serves.
 *
 * @param n   The node.
 * @param st  Filled with the state (`<onrp/ota.h>`).
 * @return 0, or `-EINVAL`.
 */
int onrp_node_update_status(struct onrp_node *n, struct onrp_ota_status *st);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_H_ */
