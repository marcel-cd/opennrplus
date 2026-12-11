// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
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

/** The address of the backend: where a node's messages go by default, past the sink. */
#define ONRP_NODE_BACKEND ONRP_MAC_LONG_ID_BACKEND
/** What a `before_…` hook returns to let the node go on. */
#define ONRP_NODE_GO      0
/** What a `before_…` hook returns to refuse. */
#define ONRP_NODE_REFUSE  1
/** How many endpoints an app may serve, the QoS 1 partners included. */
#define ONRP_NODE_EP_MAX  8U

/** @name Types */

/** What a device is in its network. Set in `struct onrp_node_cfg`. */
enum onrp_node_role {
	ONRP_NODE_ROLE_NODE, /**< A node: it joins a network and has a parent. What an app runs on. */
	ONRP_NODE_ROLE_SINK, /**< The sink: the root of a network, a gateway's radio (`<onrp/sink.h>`). */
};

/** The state of a node's link to its parent, as the `link` hook reports it. */
enum onrp_node_link {
	ONRP_NODE_LINK_OFF,       /**< The node is stopped. */
	ONRP_NODE_LINK_SEARCHING, /**< It looks for a parent. */
	ONRP_NODE_LINK_UP,        /**< It has its link: messages go. */
	ONRP_NODE_LINK_LOST,      /**< It lost its parent and looks for the next. */
};

/** What happened to a child, in `struct onrp_node_child`. */
enum onrp_node_child_event {
	ONRP_NODE_CHILD_CAME, /**< A node took this one as its parent. */
	ONRP_NODE_CHILD_WENT, /**< It left or was lost. */
};

/** How sure a message is, chosen per message in `onrp_node_send()`. */
enum onrp_node_qos {
	/**
	 * Best effort. Each link on the way confirms the message and repeats it
	 * for a while; a message that sat in a router that died is lost.
	 */
	ONRP_NODE_QOS_0,
	/**
	 * Confirmed by the far end: the sink for a node's message, the node for
	 * the sink's. Repeated until then, for the time of the setting
	 * `cvg.arq_life_ms`; a repeat is not delivered twice. Needs an endpoint
	 * declared with `ep_q1`.
	 */
	ONRP_NODE_QOS_1,
};

/** A message that arrived for one of the app's endpoints: the `data` hook's argument. */
struct onrp_node_msg {
	uint16_t ep;         /**< The endpoint it came on. */
	uint32_t from;       /**< The sender's Long RD ID; `ONRP_NODE_BACKEND`: the backend. */
	const uint8_t *data; /**< Its octets. Valid only during the hook: copy what you keep. */
	size_t len;          /**< How many octets. */
	int16_t rssi_dbm;    /**< The signal of the last hop. */
	uint8_t hops;        /**< The hop count it came with. */
	uint8_t qos;         /**< The `enum onrp_node_qos` it was sent with. */
	bool broadcast;      /**< The sink sent it to every node at once. */
};

/** A message the app sends: the `before_send` hook's argument, which may change it. */
struct onrp_node_out {
	uint32_t to;         /**< The receiver's Long RD ID, or `ONRP_NODE_BACKEND`. */
	uint16_t ep;         /**< The endpoint. */
	uint8_t qos;         /**< The `enum onrp_node_qos`. */
	const uint8_t *data; /**< Its octets; the hook may point it to others. */
	size_t len;          /**< How many octets; the hook may change it. */
};

/** A node's parent: the `parent` hook's argument. */
struct onrp_node_parent {
	uint32_t long_id;    /**< Its Long RD ID. */
	uint32_t network_id; /**< Its network. */
	uint16_t channel;    /**< The channel of its cell. */
	int16_t rssi_dbm;    /**< How strong the node hears it. */
	uint8_t cost;        /**< Its route cost to the sink; 255: it has no route. */
};

/** A child that came or went: the `child` hook's argument. */
struct onrp_node_child {
	uint32_t long_id;    /**< Its Long RD ID. */
	uint8_t event;       /**< An `enum onrp_node_child_event`. */
	bool routes;         /**< It is a router itself. */
};

/**
 * The app's hooks: how the node tells the app what happens and asks it
 * what only the app can know. Every hook is optional (NULL: the node's
 * default).
 *
 * `before_start`, `before_stop`, `before_send` and `before_join` run in
 * the thread that called the function. Every other hook runs in the
 * node's own thread (Zephyr), never in the radio's. A `before_…` hook
 * returns `ONRP_NODE_GO` or `ONRP_NODE_REFUSE`.
 */
struct onrp_node_hooks {
	/** Before the node starts: may it? Refuse while the supply is too low, say. */
	int (*before_start)(void *user);
	/** The node runs. */
	void (*started)(void *user);
	/** Before the node stops: may it? */
	int (*before_stop)(void *user);
	/** The node stopped. `why` is 0 today. */
	void (*stopped)(void *user, int why);
	/** The link to the parent changed (a node, not the sink). */
	void (*link)(void *user, enum onrp_node_link state);
	/** The node took this parent. */
	void (*parent)(void *user, const struct onrp_node_parent *parent);
	/** Its parent asks the node to route: may it? Refuse while its supply is weak, say. */
	int (*before_route)(void *user);
	/** The node routes now (`routing` true), or gave the role back. */
	void (*role)(void *user, bool routing);
	/** Before a message goes out: the hook may change it or refuse it. */
	int (*before_send)(void *user, struct onrp_node_out *msg);
	/**
	 * What became of a message: `handle` as `onrp_node_send()` returned
	 * it. `delivered` with QoS 0: its link took it; with QoS 1: the far
	 * end confirmed it.
	 */
	void (*sent)(void *user, int handle, bool delivered);
	/** A message arrived for one of the app's endpoints. */
	void (*data)(void *user, const struct onrp_node_msg *msg);
	/** A router: it passed on a message of `from`, up to the sink or down. */
	void (*forwarded)(void *user, uint32_t from, bool up);
	/** A sink or a router: a child came or went. */
	void (*child)(void *user, const struct onrp_node_child *child);
	/** Before a join (`<onrp/node_join.h>`): may the node join now? */
	int (*before_join)(void *user);
	/**
	 * A join ended. `result`: 0 joined, `-ETIMEDOUT` no network took it,
	 * `-EACCES` refused, `-ECANCELED` stopped, else an error.
	 */
	void (*joined)(void *user, int result);
	/**
	 * Every indication of the MAC, for logs and diagnostics. The octets
	 * of a PDU or an SDU are not kept (`rx.pdu`, `data.sdu` are NULL).
	 */
	void (*event)(void *user, const struct onrp_mac_ind *ind);
	/**
	 * The software update's progress: started, every 10 %, complete,
	 * failed, skipped (a file that is not this device's).
	 */
	void (*update)(void *user, const struct onrp_ota_evt *e);
	/**
	 * Take the update file in the store into use now: the network allows
	 * it, the file is this device's and checked. On Zephyr with
	 * `CONFIG_ONRP_NODE_UPDATE` the node does it itself and the hook only
	 * hears of it.
	 */
	void (*take_update)(void *user, const struct onrp_ota_evt *e);
	/**
	 * An item of the network's configuration data came, changed or went
	 * (`data` NULL), on endpoint `ep`: what the backend gives every node.
	 */
	void (*config_data)(void *user, uint16_t ep, const uint8_t *data, size_t len);
};

/**
 * An endpoint the app serves. The app sees `ep` both ways; its QoS 1
 * messages travel on `ep_q1`, a flow of their own.
 */
struct onrp_node_ep {
	uint16_t ep;    /**< The endpoint, for example `ONRP_CVG_EP_APP`. */
	uint16_t ep_q1; /**< Its QoS 1 partner, for example `ONRP_CVG_EP_APP_Q1`; 0: QoS 0 only. */
};

/** A node's configuration, given once to `onrp_node_init()`. */
struct onrp_node_cfg {
	enum onrp_node_role role;    /**< `ONRP_NODE_ROLE_NODE` for an app's node. */
	bool may_route;              /**< A node: it may become a router when its parent asks. */
	bool power_constrained;      /**< A node: tell the parent so; it gets a link that lets it sleep. */
	uint32_t long_id;            /**< 0: the node gets its Long RD ID by joining. The sink: its own. */
	uint32_t network_id;         /**< 0: the node gets its network by joining. The sink: its own. */
	uint8_t hw_model;            /**< A node: the device's model, sent in its Join Request. */
	uint16_t channel;            /**< 0: the settings' channel (there 0: search, or a quiet one). */
	const struct onrp_mac_cfg *settings;   /**< The network's settings; NULL: the build's. */
	const struct onrp_node_ep *endpoints;  /**< The endpoints the app serves. */
	uint8_t n_endpoints;         /**< How many, up to `ONRP_NODE_EP_MAX`, QoS 1 partners included. */
	const struct onrp_node_hooks *hooks;   /**< The app's hooks; NULL: none. */
	void *user;                  /**< Passed to every hook. */
	const uint8_t *vendor;       /**< The update: your product's UUID, 16 octets; NULL: no file is this device's. */
	const struct onrp_ota_store *update_store; /**< The update: the file's store; NULL: none yet. */
	const struct onrp_ota_version *runs;       /**< The update: the version it runs; a file of it is not taken again. */
};

/** What a node is doing now: filled by `onrp_node_status()`. */
struct onrp_node_status {
	enum onrp_node_role role; /**< Its role. */
	bool running;        /**< It was started. */
	bool linked;         /**< A node: it has its link. False while it joins. */
	bool pledge;         /**< It is joining: no app message goes. */
	bool routing;        /**< It routes: it has a cell of its own. */
	uint32_t long_id;    /**< Its Long RD ID. */
	uint32_t network_id; /**< Its network. */
	uint32_t parent;     /**< Its parent's Long RD ID; 0: none. */
	uint16_t channel;    /**< Its parent's channel. */
	uint8_t cost;        /**< Its parent's route cost; 255: none. */
	uint8_t children;    /**< How many children it has. */
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_TYPES_H_ */
