// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: one object for the network on a device (plan 4.5n). For app
 * developers: doc/developer/node.org; inside: doc/stack/node.org.
 *
 * The core is plain C: it holds the MAC instances, the radio multiplexer
 * of a node that may route and the data service, keeps their state across
 * restarts and calls the app's hooks. An environment runs it — the
 * simulator's (tests) or Zephyr's (onrp_node_init(), 4.5n-2).
 */

#ifndef ONRP_NODE_H_
#define ONRP_NODE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/mac/hdr.h>
#include <onrp/net.h>
#include <onrp/phy/mux.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONRP_NODE_BACKEND ONRP_MAC_LONG_ID_BACKEND /* where a member's messages go */
#define ONRP_NODE_GO      0           /* a before-hook: go on */
#define ONRP_NODE_REFUSE  1           /* ... refuse it */
#define ONRP_NODE_EP_MAX  8U

enum onrp_node_role {
	ONRP_NODE_MEMBER, /* joins a network: a PT (and an FT while it routes) */
	ONRP_NODE_SINK,   /* the root: an FT without a parent */
};

enum onrp_node_link {
	ONRP_NODE_LINK_OFF,
	ONRP_NODE_LINK_SEARCHING,
	ONRP_NODE_LINK_UP,
	ONRP_NODE_LINK_LOST,
};

enum onrp_node_child_event { ONRP_NODE_CHILD_CAME, ONRP_NODE_CHILD_WENT };

/* A message for one of the app's endpoints. */
struct onrp_node_msg {
	uint16_t ep;
	uint32_t from;       /* Long RD ID (ONRP_NODE_BACKEND: the backend) */
	const uint8_t *data; /* valid during the hook */
	size_t len;
	int16_t rssi_dbm;
	uint8_t hops;        /* Hop-count it came with */
};

/* One the app sends; a before_send may replace data and len. */
struct onrp_node_out {
	uint32_t to;
	uint16_t ep;
	const uint8_t *data;
	size_t len;
};

/* An FT: a parent, or one to become it. */
struct onrp_node_ft {
	uint32_t long_id;
	uint32_t network_id;
	uint16_t channel;
	int16_t rssi_dbm;
	uint8_t cost;        /* its route cost (255: no route) */
};

struct onrp_node_child {
	uint32_t long_id;
	uint8_t event;       /* enum onrp_node_child_event */
	bool routes;
};

/* Every member optional (NULL: the node's default). doc/developer/node.org;
 * before_parent, before_child, airtime and the join's come with the MAC's
 * own hooks (4.5n). */
struct onrp_node_hooks {
	int (*before_start)(void *user);
	void (*started)(void *user);
	int (*before_stop)(void *user);
	void (*stopped)(void *user, int why);
	void (*link)(void *user, enum onrp_node_link state);
	void (*parent)(void *user, const struct onrp_node_ft *parent);
	int (*before_route)(void *user);
	void (*role)(void *user, bool routing);
	int (*before_send)(void *user, struct onrp_node_out *msg);
	void (*sent)(void *user, int handle, bool delivered);
	void (*data)(void *user, const struct onrp_node_msg *msg);
	void (*forwarded)(void *user, uint32_t from, bool up);
	void (*child)(void *user, const struct onrp_node_child *child);
	void (*event)(void *user, const struct onrp_mac_ind *ind);
};

struct onrp_node_ep {
	uint16_t ep;
};

struct onrp_node_cfg {
	enum onrp_node_role role;
	bool may_route;              /* member */
	bool power_constrained;      /* member: Power Const (-4 6.4.2.4) */
	uint32_t long_id;            /* own Long RD ID */
	uint16_t channel;            /* 0: scan / search */
	const struct onrp_mac_cfg *settings; /* NULL: the build's */
	const struct onrp_node_ep *endpoints;
	uint8_t n_endpoints;
	const struct onrp_node_hooks *hooks;
	void *user;
};

/* What runs the core: a MAC instance onto a radio interface, with its
 * timer and clock; its indications then to onrp_node_mac_ind(). Slot 0:
 * the PT or a sink's FT, slot 1: a member's FT. */
struct onrp_node_env {
	struct onrp_phy *radio;
	int (*attach)(void *ctx, int slot, struct onrp_mac *mac, struct onrp_phy *phy,
		      enum onrp_mac_role role, uint32_t long_id, const struct onrp_mac_cfg *cfg);
	void *ctx;
};

/* The fields are the node's; read them through the functions below. */
struct onrp_node {
	struct onrp_node_cfg cfg;
	struct onrp_node_env env;
	struct onrp_mac_cfg settings;
	struct onrp_net_ep eps[ONRP_NODE_EP_MAX];
	struct onrp_mac pt;
	struct onrp_mac ft;
	struct onrp_phy_mux mux;
	struct onrp_net net;
	bool attached;
	bool running;
	bool linked;  /* a member: associated */
	uint8_t own_cost;
	/* MAC keys by Key Index (S1, K2): up to two pairs, one seals. */
	struct {
		bool valid;
		uint8_t index;
		uint8_t cipher[16];
		uint8_t integrity[16];
	} key[2];
	int8_t seal;  /* the slot that seals, -1 none */
};

/* Set up (nothing on air); env runs it. 0, -EINVAL. */
int onrp_node_init_env(struct onrp_node *n, const struct onrp_node_cfg *cfg,
		       const struct onrp_node_env *env);
/* Run / stop; what it keeps stays for the next start. */
int onrp_node_start(struct onrp_node *n);
int onrp_node_stop(struct onrp_node *n);
/* A message to `to` (ONRP_NODE_BACKEND, or at a sink a member): a
 * handle (> 0) for the sent hook, or < 0 (-EAGAIN no link now, -EPERM a
 * before_send refused, -EMSGSIZE, -ENOBUFS). */
int onrp_node_send(struct onrp_node *n, uint32_t to, uint16_t ep, const void *data, size_t len);
/* The environment: every indication of either MAC instance. */
void onrp_node_mac_ind(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_mac_ind *ind);
/* MAC keys (S1, K2) by Key Index: add a pair (opened from now on), seal
 * with one, forget one. Kept across restarts. */
int onrp_node_keys_set(struct onrp_node *n, uint8_t index, const uint8_t cipher[16],
		       const uint8_t integrity[16]);
int onrp_node_keys_use(struct onrp_node *n, uint8_t index);
int onrp_node_keys_drop(struct onrp_node *n, uint8_t index);
/* A member's own cost (rule A1); kept across restarts. */
int onrp_node_cost_set(struct onrp_node *n, uint8_t cost);
/* The building blocks, for apps and tests that need them. */
struct onrp_mac *onrp_node_pt(struct onrp_node *n);
struct onrp_mac *onrp_node_ft(struct onrp_node *n);
struct onrp_net *onrp_node_net(struct onrp_node *n);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_H_ */
