// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Multi-hop scenarios: a gateway, routers and leaves, each a
 * node (<onrp/node.h>) in one simulated world: a gateway the sink,
 * the others members that may route (routers) or not (leaves). Every associated
 * node reports to the backend at a fixed pace; the gateway counts what
 * arrives per node — how many, over how many hops, the longest time
 * without one. Roles and channels are set by hand: a node looks
 * for its parent on one channel only, so the channels make the tree.
 */

#ifndef ONRP_TEST_SIM_MESH_NET_H_
#define ONRP_TEST_SIM_MESH_NET_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/mac.h>
#include <onrp/node.h>
#include <onrp/sim.h>

#define MESH_MAX   40
#define MESH_GW_ID 0x00000100U

enum mesh_kind {
	MESH_GW,
	MESH_ROUTER,
	MESH_LEAF,
};

struct mesh_node {
	enum mesh_kind kind;
	int ix;                 /* the simulator's node */
	uint32_t long_id;
	struct onrp_node dev;   /* its node: dev.pt, dev.ft, dev.mux, dev.net */
	bool by_hand;           /* a router set by hand: the test starts its FT,
				 * not its parent's word (E1) */
	bool late;              /* not started by mesh_start(): mesh_start_node() */
	/* What happened */
	bool assoc;             /* the PT is associated */
	uint64_t assoc_at;      /* world time of the last association */
	uint32_t seq;           /* reports handed to the data service */
	uint32_t sent_ok, sent_lost;
	uint32_t fwd;           /* router: uplinks forwarded */
	uint32_t role_on, role_off; /* the role hook: it routes, it no longer does */
	/* At the gateway, this node's reports */
	uint32_t got;
	uint8_t hops;           /* Hop-count of the last one */
	uint64_t last_got;      /* world time */
	uint64_t max_gap;       /* longest time between two */
	/* ... their time on the way: when each was sent (by its number), the
	 * last one's delay_ms, and how far delay_ms was from the world's
	 * time at most, ms: below it, above it. */
	uint64_t sent_at[8];
	int32_t delay_ms, delay_under, delay_over;
	/* Downlinks it got: how many, the last one's Hop-count, when */
	uint32_t dl_got;
	uint8_t dl_hops;
	uint64_t dl_at;
	int32_t dl_delay_ms;    /* the last one's delay_ms */
	/* Messages to all: how many, which (bit n: the one whose first
	 * octet is n), the last one's Hop-count and sender */
	uint32_t all_got;
	uint64_t all_seen;
	uint8_t all_hops;
	uint32_t all_from;
	/* The update: its events, when it got the update's control
	 * (CDD) last and which number, when its transfer began and ended. */
	uint32_t upd[ONRP_OTA_EVT_ASKED + 1];
	uint8_t upd_why;
	uint64_t upd_start_at, upd_done_at, take_at, high_load_at;
	uint32_t cdd_got;
	uint64_t cdd_at;
};

struct mesh {
	struct onrp_sim *w;
	uint8_t routers_per_parent; /* mesh.routers_per_parent of every node; 0: the default */
	uint16_t router_idle_s;     /* mesh.router_idle_s of every node; 0: the default */
	bool no_beacon_channel;     /* beacon.network_channel 0 for every node */
	uint8_t mcs;                /* the firmware's MCS (C2) of the next nodes; 0: 3 */
	void (*tune)(struct onrp_mac_cfg *cfg); /* the test's own settings on top; NULL: none */
	const uint8_t *vendor;      /* the update: the next nodes' vendor UUID and model */
	uint8_t hw_model;
	int n;
	struct mesh_node node[MESH_MAX];
};

/* The scenario's state (one at a time); world_init() the world first. */
struct mesh *mesh_init(struct onrp_sim *w);

/* A node at (x, y) metres: the gateway, its cell on `cell`; a router
 * looking for its parent on `up`, its own cell on `cell`; a leaf looking
 * on `up`. Returns its index in m->node. Keys set, not started. */
int mesh_gw(struct mesh *m, int32_t x, int32_t y, uint16_t cell);
int mesh_router(struct mesh *m, int32_t x, int32_t y, uint16_t up, uint16_t cell);
int mesh_leaf(struct mesh *m, int32_t x, int32_t y, uint16_t up);
/* A node that may route (rule E1): its FT started on its
 * parent's word and stopped when that ends (the node does it). */
int mesh_capable(struct mesh *m, int32_t x, int32_t y, uint16_t up, uint16_t cell);

void mesh_start(struct mesh *m);
void mesh_start_node(struct mesh *m, int i);
/* Node i off (it dies; a gateway restarts: mesh_start_node() again). */
void mesh_stop_node(struct mesh *m, int i);

/* Run for `ms`; every `every_ms` each associated node sends a report. */
void mesh_run(struct mesh *m, uint32_t ms, uint32_t every_ms);

/* Node i's parent (index), -1 none. */
int mesh_parent(const struct mesh *m, int i);

/* One line per node on the console. */
void mesh_print(const struct mesh *m);

/* The tree's shape (mesh_sum.c): nodes whose FT runs, nodes without a
 * parent, how many at each depth (1: the gateway's children). */
#define MESH_DEPTH_MAX 8
struct mesh_shape {
	unsigned int routers;
	unsigned int idle;      /* routers without a child */
	unsigned int orphans;
	unsigned int depth;
	unsigned int at_depth[MESH_DEPTH_MAX];
};
void mesh_sum(const struct mesh *m, struct mesh_shape *s);
/* Nodes whose chain of parents comes back to itself (rule L1: 0). */
int mesh_loops(const struct mesh *m);
void mesh_sum_print(const char *what, const struct mesh_shape *s);

/* Rule T3, asserted: no operation overlapped, ran late or was refused on
 * any node, and every router's plan fit. */
void mesh_check(const struct mesh *m);

#endif /* ONRP_TEST_SIM_MESH_NET_H_ */
