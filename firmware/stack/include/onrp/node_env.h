// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's environment (doc/stack/node.org): what runs the
 * core — the simulator's (<onrp/sim/node_env.h>) or Zephyr's
 * (<onrp/node_zephyr.h>). Not for apps. Included by <onrp/node.h>, after
 * the types it uses.
 */

#ifndef ONRP_NODE_ENV_H_
#define ONRP_NODE_ENV_H_

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_node;

/* What the node hands its environment to run in its own thread: a hook
 * and what follows it. The environment only queues it. */
enum onrp_node_evt_type {
	ONRP_NODE_EVT_STARTED,
	ONRP_NODE_EVT_STOPPED,
	ONRP_NODE_EVT_LINK,
	ONRP_NODE_EVT_PARENT,
	ONRP_NODE_EVT_ROUTE,     /* the parent's word (E1): before_route, then the FT */
	ONRP_NODE_EVT_SENT,
	ONRP_NODE_EVT_DATA,
	ONRP_NODE_EVT_FORWARDED,
	ONRP_NODE_EVT_CHILD,
	ONRP_NODE_EVT_MAC,       /* the event hook */
	ONRP_NODE_EVT_JOINED,    /* the joined hook (a service's) */
	ONRP_NODE_EVT_UPDATE,    /* the update hook, or take_update (TAKE) */
	ONRP_NODE_EVT_CDD,       /* the cdd hook: msg.ep, msg.data, msg.len (copied as DATA's) */
	ONRP_NODE_EVT_UNANSWERED, /* the service's unanswered hook: none of the app's */
};

struct onrp_node_evt {
	uint8_t type;
	bool join; /* LINK, PARENT: a join's link, none of the app's (J1) */
	union {
		enum onrp_node_link link;
		struct onrp_node_parent parent;
		bool route;
		struct {
			int handle;
			bool delivered;
		} sent;
		/* Its data is the data service's: valid during post() only. An
		 * environment that queues the event copies msg.len octets and
		 * sets msg.data to its copy for onrp_node_evt_run()
		 * (a message is up to ONRP_NET_SDU_MAX octets, the event small). */
		struct onrp_node_msg msg;
		struct {
			uint32_t from;
			bool up;
		} fwd;
		struct onrp_node_child child;
		struct onrp_mac_ind mac;
		int joined;
		uint8_t unanswered; /* UNANSWERED: parents in a row */
		struct onrp_ota_evt update;
	};
};

/* The event carries octets in msg (DATA, CDD) an environment that queues
 * it copies. */
static inline bool onrp_node_evt_has_msg(const struct onrp_node_evt *e)
{
	return e->type == ONRP_NODE_EVT_DATA || e->type == ONRP_NODE_EVT_CDD;
}

/* What runs the core; every callback gets ctx.
 *  - attach: a MAC instance onto a radio interface, with its timer and
 *    clock (onrp_mac_init()); its indications then to
 *    onrp_node_mac_ind(), with the lock held. Slot 0: the PT or a sink's
 *    FT, slot 1: a member's FT.
 *  - post: onrp_node_evt_run() later, in the node's thread; NULL: at
 *    once (the simulator). One that does not fit is dropped and counted
 *    by the environment.
 *  - lock / unlock: around every input of the core (indications, the
 *    functions below); NULL: one thread (the simulator).
 *  - kept: what the node keeps across restarts changed (store it); NULL:
 *    nothing is stored.
 *  - starting: before each start (locked, the radio idle): the radio for
 *    the role (its power profile); NULL: nothing to do.
 *  - busy: asked before each start, after the app's before_start: true
 *    when the radio is not the node's now (a test tool has it, it is
 *    off) — the start ends with -ECANCELED; NULL: never.
 *  - mux_lock / mux_unlock: a router's radio multiplexer's table lock
 *    (<onrp/phy/mux.h>: the responder may run in an interrupt); NULL: one
 *    context (the simulator). */
struct onrp_node_env {
	struct onrp_phy *radio;
	int (*attach)(void *ctx, int slot, struct onrp_mac *mac, struct onrp_phy *phy,
		      enum onrp_mac_role role, uint32_t long_id, const struct onrp_mac_cfg *cfg);
	void (*post)(void *ctx, const struct onrp_node_evt *e);
	void (*lock)(void *ctx);
	void (*unlock)(void *ctx);
	void (*kept)(void *ctx);
	void (*starting)(void *ctx, enum onrp_node_role role);
	bool (*busy)(void *ctx);
	onrp_phy_mux_lock_t mux_lock;
	onrp_phy_mux_unlock_t mux_unlock;
	void *ctx;
};

/* A service of the stack's own on the node (the join, CONFIG_ONRP_NODE_JOIN):
 * the node's messages on its endpoint go to it instead of the app, and it
 * hears the link; both in the node's thread, before the app's hooks.
 * start, stop (each may be NULL), in the caller's thread: its part of
 * onrp_node_start() and onrp_node_stop(). start: 0 the node starts as it
 * is, 1 the service brings it into a network itself (a device without
 * one: its join), a negative errno ends the call. stop: true when it
 * ended something of its own. The service itself starts and stops the
 * node with onrp_node_start_plain() and onrp_node_stop_plain()
 * (<onrp/node_adv.h>). unanswered (may be NULL), in the node's thread: a
 * member's parents answered none of its Association Requests, `times`
 * in a row since it was last associated (a key change it missed, K2:
 * its join brings it back). */
struct onrp_node_svc {
	uint16_t ep;
	void (*msg)(void *ctx, const struct onrp_node_msg *m);
	void (*link)(void *ctx, enum onrp_node_link state);
	void (*unanswered)(void *ctx, unsigned int times);
	int (*start)(void *ctx);
	bool (*stop)(void *ctx);
	void *ctx;
};
void onrp_node_svc_set(struct onrp_node *n, const struct onrp_node_svc *svc);
/* An endpoint of the stack's own beside the app's (the node not
 * started), for QoS 0 and QoS 1 as an app's. A message of the stack's own
 * to the backend on it, past the app's before_send hook: the handle (> 0)
 * or a negative errno as onrp_node_send()'s; -EAGAIN while the node
 * joins. */
void onrp_node_own_endpoint(struct onrp_node *n, uint16_t ep);
int onrp_node_own_send(struct onrp_node *n, uint16_t ep, enum onrp_node_qos qos, const void *data,
		       size_t len);
/* An event for the node's thread, from a service. */
void onrp_node_post(struct onrp_node *n, const struct onrp_node_evt *e);

/* Every indication of either MAC instance (the environment's lock held). */
void onrp_node_mac_ind(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_mac_ind *ind);
/* An event posted earlier, in the node's thread (no lock held). */
void onrp_node_evt_run(struct onrp_node *n, const struct onrp_node_evt *e);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_ENV_H_ */
