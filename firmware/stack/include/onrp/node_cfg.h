// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's configuration: the app's hooks, its endpoints, what
 * onrp_node_init() is given and what onrp_node_status() fills. Included by
 * <onrp/node.h>; the comments in the form "slash, two stars" are the API
 * page's text (doc/node/api.org).
 */

#ifndef ONRP_NODE_CFG_H_
#define ONRP_NODE_CFG_H_

#include <onrp/node_types.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @name Configuration and hooks */

/**
 * The app's hooks: how the node tells the app what happens and asks it
 * what only the app can know. Every hook is optional: leave out (NULL)
 * what the app does not need. The struct must stay valid while the node
 * exists: make it `static const`.
 *
 * `before_start`, `before_stop`, `before_send` and `before_join` run in
 * the thread that called the function, before it does anything; they
 * return `ONRP_NODE_GO` or `ONRP_NODE_REFUSE`. Every other hook runs in
 * the node's own thread, never in the radio's: keep it short, and call
 * any function of the node from it except `onrp_node_init()`. `user` is
 * the pointer from `struct onrp_node_cfg`.
 */
struct onrp_node_hooks {
	/**
	 * Asked by `onrp_node_start()`: may the node start? Refuse while the
	 * supply is too low, say; the call then returns `-ECANCELED`.
	 */
	int (*before_start)(void *user);
	/** The node was started and looks for its parent. */
	void (*started)(void *user);
	/**
	 * Asked by `onrp_node_stop()`: may the node stop? If the hook refuses,
	 * the call returns `-ECANCELED`.
	 */
	int (*before_stop)(void *user);
	/** The node stopped. `reason` is always 0 today. */
	void (*stopped)(void *user, int reason);
	/**
	 * The link to the parent changed; `state` is the new one. The hook an
	 * app needs first: send when it reports `ONRP_NODE_LINK_UP`. Not
	 * called on the sink.
	 */
	void (*link)(void *user, enum onrp_node_link state);
	/** The node took this parent: at its first link and whenever it moves to another. */
	void (*parent)(void *user, const struct onrp_node_parent *parent);
	/**
	 * A node that may route: its parent asks it to become a router. May
	 * it? Refuse while its supply is weak, say.
	 */
	int (*before_route)(void *user);
	/**
	 * The node became a router (`routing` true), or gave the role back:
	 * no child came, or the times it needs for its own parent left it no
	 * room to begin.
	 */
	void (*role)(void *user, bool routing);
	/**
	 * Asked by `onrp_node_send()` for every message of the app: the hook
	 * may change the message in `msg` or refuse it; the call then returns
	 * `-EPERM`.
	 */
	int (*before_send)(void *user, struct onrp_node_out *msg);
	/**
	 * What became of a message, once for every handle `onrp_node_send()`
	 * returned. `delivered` true: with QoS 0 the parent took it, with QoS
	 * 1 the gateway confirmed it. False: it was given up, and the app
	 * sends it again if it still matters. Its buffer is free now.
	 */
	void (*sent)(void *user, int handle, bool delivered);
	/**
	 * A message arrived on one of the app's endpoints. `msg` and its
	 * bytes are valid only during the hook.
	 */
	void (*received)(void *user, const struct onrp_node_msg *msg);
	/**
	 * A router: it passed on a message of the node `from` (its Long RD
	 * ID), `up` towards the sink or down. For counters and LEDs; the
	 * message itself is not the app's.
	 */
	void (*forwarded)(void *user, uint32_t from, bool up);
	/** A router or the sink: a node took it as its parent, or left it. */
	void (*child)(void *user, const struct onrp_node_child *child);
	/**
	 * Asked before every join: may the node join now? If the hook
	 * refuses, `onrp_node_join()` returns `-ECANCELED`; a try of the
	 * node's own (`onrp_node_start()` without a network) is made again
	 * after its pause. For those tries the hook runs in the system work
	 * queue's thread.
	 */
	int (*before_join)(void *user);
	/**
	 * A join ended. `result`: 0 the node joined and looks for its parent
	 * as a node of its network; `-ETIMEDOUT` no network that lets devices
	 * in took it in time; `-EACCES` the network refused it;
	 * `-ECANCELED` `onrp_node_join_stop()` ended it; else another
	 * negative errno. After a failure the node is as it was before; a
	 * device without a network that was started tries again by itself.
	 */
	void (*joined)(void *user, int result);
	/**
	 * Every event of the radio protocol below the node, for logs and
	 * diagnostics (`struct onrp_mac_ind`, `<onrp/mac/ind.h>`). They are
	 * frequent: most apps leave it out. The bytes of a received block are
	 * not kept (`rx.pdu` and `data.sdu` are NULL).
	 */
	void (*event)(void *user, const struct onrp_mac_ind *event);
	/**
	 * The software update's progress, a `struct onrp_ota_evt`: started,
	 * every 10 %, complete, failed, or skipped because the file is not
	 * for this device.
	 */
	void (*update)(void *user, const struct onrp_ota_evt *event);
	/**
	 * The update file is complete, checked and for this device, and the
	 * network allows taking it into use. On Zephyr with
	 * `CONFIG_ONRP_NODE_UPDATE` the node does that itself and the hook
	 * only hears of it; elsewhere the app does it here.
	 */
	void (*take_update)(void *user, const struct onrp_ota_evt *event);
	/**
	 * An item of the network's configuration data came or changed on
	 * endpoint `endpoint`, or was removed (`data` NULL). See
	 * `onrp_node_config_data_get()`.
	 */
	void (*config_data)(void *user, uint16_t endpoint, const uint8_t *data, size_t len);
};

/**
 * A node's configuration, given once to `onrp_node_init()`, which copies
 * it. Start from `{0}` and set what the app needs: on an app's node that
 * is the role and the hooks. What `endpoints` and `hooks` point to is not
 * copied and must stay valid: make both `static const`.
 */
struct onrp_node_cfg {
	/** `ONRP_NODE_ROLE_NODE` for an app's node. */
	enum onrp_node_role role;
	/**
	 * The node may become a router when its parent asks. For a device
	 * that can keep its receiver on. Needs `CONFIG_ONRP_NODE_ROUTING`:
	 * without it `onrp_node_init()` returns `-ENOTSUP`.
	 */
	bool may_route;
	/**
	 * The device should save power: its parent gives it a link that lets
	 * it sleep, and after a search that found nothing it pauses before the
	 * next (up to the network's `mesh.search_pause_max_s`). False, on
	 * mains: it always listens, and searches on without pauses, so it is
	 * back as soon as its parent is.
	 */
	bool power_constrained;
	/**
	 * The device's Long RD ID, its address in the network. Leave 0 on a
	 * node: it gets its ID when it joins and keeps it in flash. The sink
	 * sets its own.
	 */
	uint32_t long_id;
	/** The network's ID. Leave 0 on a node: joining gives it. The sink must set its own. */
	uint32_t network_id;
	/**
	 * The number the cloud knows this board by, sent when the node
	 * joins: `CONFIG_ONRP_NODE_HW_MODEL`. An update file made for
	 * another model is refused.
	 */
	uint8_t hw_model;
	/** The radio channel. Leave 0: the channel of the network's settings; a node searches. */
	uint16_t channel;
	/** The network's settings. Leave NULL: those of the build's settings file. */
	const struct onrp_mac_cfg *settings;
	/**
	 * The endpoints the app sends and gets messages on. An endpoint is a
	 * 16-bit number that says which app a message is for, like a port.
	 * Leave NULL: the app has its own, `ONRP_NODE_ENDPOINT_APP`. Only an
	 * app that needs other endpoints gives a list; it then has those and
	 * no other. Not copied: `static const`.
	 *
	 * A number of your own: even, from 0x0100 to 0x40FE, not 0x1C6E to
	 * 0x1C7B (OpenNR+'s). An odd one: `-EINVAL`. The number after each is
	 * the stack's, for the endpoint's QoS 1 messages on air. Every
	 * endpoint takes QoS 0 and QoS 1 messages: `qos` of
	 * `onrp_node_send()` says which, per message.
	 */
	const uint16_t *endpoints;
	/**
	 * The number of entries in `endpoints`; 0 with NULL. More than
	 * `ONRP_NODE_ENDPOINTS_MAX`: `-EINVAL`.
	 */
	uint8_t endpoint_count;
	/** The app's hooks; NULL: none. Not copied: `static const`. */
	const struct onrp_node_hooks *hooks;
	/** Any pointer of the app's, passed to every hook as `user`. May be NULL. */
	void *user;
	/**
	 * The update: the product's UUID, 16 bytes; the node takes only a
	 * file made for it. Leave NULL on Zephyr: it is
	 * `CONFIG_ONRP_NODE_UPDATE_PRODUCT_UUID`.
	 */
	const uint8_t *product_uuid;
	/** The update: where the file is kept. Leave NULL on Zephyr: the board's external flash. */
	const struct onrp_ota_store *update_store;
	/**
	 * The update: the version the device runs; a file of that version is
	 * not taken again. Leave NULL on Zephyr: the running image's.
	 */
	const struct onrp_ota_version *running_version;
};

/** What a node is doing now: filled by `onrp_node_status()`. */
struct onrp_node_status {
	enum onrp_node_role role; /**< The node's role: a node or the sink. */
	bool running;        /**< True while the node is started. */
	/**
	 * True while the node has a link to its parent, so messages can be sent.
	 * False while it is joining.
	 */
	bool linked;
	/**
	 * True while the node is joining a network. The app cannot send messages
	 * then.
	 */
	bool joining;
	/**
	 * True while the node is a router: other nodes use it as their parent.
	 */
	bool routing;
	/**
	 * The node's own address in the network (its Long RD ID). Before it
	 * has joined: a temporary one, 0x10000 or higher.
	 */
	uint32_t long_id;
	uint32_t network_id; /**< The ID of the node's network. */
	/**
	 * The address (Long RD ID) of the node's parent. 0: it has no parent
	 * now.
	 */
	uint32_t parent;
	uint16_t channel;    /**< The radio channel (carrier number) of its parent's cell. */
	uint8_t cost;        /**< What its parent's path to the sink costs, about 8 per hop; 255: none. */
	uint8_t children;    /**< A router or the sink: how many nodes have it as their parent. */
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_CFG_H_ */
