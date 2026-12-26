// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's types: what an app gives the node and gets from it. Part of
 * <onrp/node.h>, which includes it. The comments in the form
 * "slash, two stars" are the API's documentation: doc/node/api.org is made
 * from them (make -C doc api) — no plan numbers or rule IDs in those.
 */

#ifndef ONRP_NODE_TYPES_H_
#define ONRP_NODE_TYPES_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/cdd.h>
#include <onrp/mac/core.h>
#include <onrp/mac/hdr.h>
#include <onrp/net.h>
#include <onrp/ota.h>
#include <onrp/phy/mux.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @name Constants */

/**
 * The address of the app's backend, behind the gateway: `to` of every
 * message a node sends, `from` of every message it gets. A node needs no
 * other address.
 */
#define ONRP_NODE_BACKEND 0xFFFFFFFEU
/**
 * Every node of the network, the broadcast address: `to` of a message a
 * node sends to all the others (`onrp_node_send()`).
 */
#define ONRP_NODE_BROADCAST 0xFFFFFFFFU
/** What a `before_…` hook returns to let the node go on. */
#define ONRP_NODE_GO      0
/** What a `before_…` hook returns to refuse. */
#define ONRP_NODE_REFUSE  1
/** The most endpoints an app may declare. */
#define ONRP_NODE_ENDPOINTS_MAX  4U
/**
 * The endpoint for an app's own messages: what goes on it is the app's, in
 * the app's own format. The gateway and the cloud pass it on as it is.
 */
#define ONRP_NODE_ENDPOINT_APP      0x1C74U

/** @name Types */

/** What a device is in its network. Set in `struct onrp_node_cfg`. */
enum onrp_node_role {
	ONRP_NODE_ROLE_NODE, /**< A node: it joins a network and has a parent. What an app runs on. */
	ONRP_NODE_ROLE_SINK, /**< The sink: the root of a network, a gateway's radio (`<onrp/sink.h>`). */
};

/**
 * The state of a node's link to its parent, as the `link` hook reports
 * it. Messages go only in `ONRP_NODE_LINK_UP`. While the node joins, the
 * hook stays silent: the join's own link is not the app's.
 */
enum onrp_node_link {
	ONRP_NODE_LINK_OFF,       /**< The node is stopped. */
	ONRP_NODE_LINK_SEARCHING, /**< It was started and looks for a parent. */
	/**
	 * The node has a link to its parent: messages can be sent, and the ones
	 * that waited go out now.
	 */
	ONRP_NODE_LINK_UP,
	/** The node lost its parent and looks for another one by itself. */
	ONRP_NODE_LINK_LOST,
};

/** What happened to a child, in `struct onrp_node_child`. */
enum onrp_node_child_event {
	ONRP_NODE_CHILD_CAME, /**< A node took this one as its parent. */
	ONRP_NODE_CHILD_WENT, /**< The child left or was lost. */
};

/** How sure a message is, chosen per message in `onrp_node_send()`. */
enum onrp_node_qos {
	/**
	 * Best effort, for readings that come again anyway. Each link on the
	 * way confirms the message and repeats it for up to 60 s; a message
	 * that sat in a router that died is lost. Needs a link when sent.
	 */
	ONRP_NODE_QOS_0,
	/**
	 * Confirmed end to end, for what must arrive: by the gateway for a
	 * node's message, by the node for the backend's. Repeated until then,
	 * for up to 5 minutes (the setting `cvg.arq_life_ms`); a repeat is not
	 * delivered twice. May be sent without a link: it waits for one.
	 */
	ONRP_NODE_QOS_1,
};

/** `delay_ms` of a received message when its time on the way is not known. */
#define ONRP_NODE_DELAY_UNKNOWN (-1)

/**
 * A message that arrived for one of the app's endpoints: the `received`
 * hook's argument. It is valid only during the hook.
 */
struct onrp_node_msg {
	/** The endpoint the app declared, also for a message that came with QoS 1. */
	uint16_t endpoint;
	/**
	 * Who sent it. On a node `ONRP_NODE_BACKEND`, or the Long RD ID of the
	 * node that sent it (answer it with `onrp_node_send()` to that), also
	 * for a message to all. On the sink the Long RD ID of the node that
	 * sent it.
	 */
	uint32_t from;
	/**
	 * The message's bytes, as the sender gave them. Copy what you need
	 * after the hook returns.
	 */
	const uint8_t *data;
	size_t len;          /**< The length of the message in bytes, up to 1500. */
	/**
	 * How strong the last hop was received, in dBm. The last hop: on a node
	 * its parent's transmission, on the sink that of the child that handed
	 * the message over.
	 */
	int16_t rssi_dbm;
	/** The signal-to-noise ratio of the last hop, in dB. */
	int8_t snr_db;
	/**
	 * The power the last hop's sender transmitted with, in dBm, as its radio
	 * said in the block's header. `tx_power_dbm - rssi_dbm` is that hop's
	 * path loss in dB.
	 */
	int8_t tx_power_dbm;
	/**
	 * How long the message was on its way, in milliseconds: from
	 * `onrp_node_send()` on the sending device (a message from the backend:
	 * from the sink) until this device received it. Most of it is waiting:
	 * at every hop the message waits for the link's next turn, up to the
	 * link's period (1 s by default), and again when a block had to be
	 * repeated.
	 *
	 * The devices on the way add up their own times, so no clocks have to
	 * agree. Each counts the wait for its link's turn ahead, from the link's
	 * schedule: right within a few milliseconds per hop, unless a turn was
	 * skipped. On a link without a slot (random access) the wait for the
	 * channel and a repeated request are not counted: the delay is then too
	 * short by that wait. `ONRP_NODE_DELAY_UNKNOWN` (-1) for a message sent
	 * to every node at once (`broadcast`) and for one whose sender gave no
	 * time.
	 */
	int32_t delay_ms;
	uint8_t hops;        /**< The number of hops the message travelled; from another node, up to the gateway and down. */
	uint8_t qos;         /**< The `enum onrp_node_qos` it was sent with. */
	bool broadcast;      /**< It went to every node at once, not to this one alone: from the backend or from another node (`from`). */
	/**
	 * True for a message of a join (the CoJP endpoint) over a link without
	 * security: anybody may have sent it, and `from` is what the sender says.
	 * Always false on every other endpoint.
	 */
	bool join;
	/**
	 * On the sink, while `onrp_sink_other_gateways_set()` is on: the Long
	 * RD ID of the node a node sent this message to, one not under this
	 * gateway. Hand it on to the gateway that has that node, whose sink
	 * sends it down with `onrp_sink_send_from()`. `delay_ms` and `hops`
	 * are then those of the way up. 0 for every other message.
	 */
	uint32_t to;
	/**
	 * With `to`: the sender's number of the message, for
	 * `onrp_sink_tell()` when it was sent with QoS 1.
	 */
	uint16_t num;
};

/**
 * A message on its way out: the `before_send` hook's argument, filled
 * with what `onrp_node_send()` was given. The hook may change any field;
 * the node sends what it finds here afterwards and checks it as it
 * checks the call's arguments.
 */
struct onrp_node_out {
	uint32_t to;         /**< `ONRP_NODE_BACKEND` or a node's Long RD ID. */
	uint16_t endpoint;   /**< The endpoint the message travels on. */
	uint8_t qos;         /**< How it is sent: an `enum onrp_node_qos`. */
	/**
	 * The message's bytes. The hook may point it to other bytes, which must
	 * stay valid until the hook returns.
	 */
	const uint8_t *data;
	size_t len;          /**< The length of the message in bytes. */
};

/** The parent a node took: the `parent` hook's argument. The gateway's radio, or a router. */
struct onrp_node_parent {
	uint32_t long_id;    /**< The parent's address (Long RD ID). */
	uint32_t network_id; /**< The ID of the parent's network. */
	uint16_t channel;    /**< The radio channel (carrier number) of its cell. */
	int16_t rssi_dbm;    /**< How strong the node hears it, in dBm. */
	/** What its path to the sink costs: 0 the sink itself, about 8 more per hop; 255: no path. */
	uint8_t cost;
};

/** A child that came or went: the `child` hook's argument. */
struct onrp_node_child {
	uint32_t long_id;    /**< The child's address (Long RD ID). */
	uint8_t event;       /**< An `enum onrp_node_child_event`. */
	bool routes;         /**< True when the child is a router itself. */
	/**
	 * True for a device that is joining: its link has no security and
	 * carries the join only, and `long_id` is what it says, not proven. It
	 * may be a stranger. It is no child of the network until it comes again
	 * with this false.
	 */
	bool join;
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_TYPES_H_ */
