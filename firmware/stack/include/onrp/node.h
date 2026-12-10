// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: one object for the network on a device (plan 4.5n). For app
 * developers: doc/developer/node.org; inside: doc/stack/node.org.
 *
 * The core is plain C: it holds the MAC instances, the radio multiplexer
 * of a node that may route and the data service, keeps their state across
 * restarts and calls the app's hooks. An environment runs it — the
 * simulator's (<onrp/sim/node_env.h>) or Zephyr's (<onrp/node_zephyr.h>).
 */

#ifndef ONRP_NODE_H_
#define ONRP_NODE_H_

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

#define ONRP_NODE_BACKEND ONRP_MAC_LONG_ID_BACKEND /* where a member's messages go */
#define ONRP_NODE_GO      0                        /* a before-hook: go on */
#define ONRP_NODE_REFUSE  1                        /* ... refuse it */
#define ONRP_NODE_EP_MAX  8U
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

/* How sure a message is (rule Q1), chosen per message. */
enum onrp_node_qos {
	/* Best effort: each link on the way confirms it (and repeats it for
	 * a while); one that sat in a router that died is lost. */
	ONRP_NODE_QOS_0,
	/* Confirmed by the far end — the sink for a member's, the member for
	 * the sink's — and repeated until then, for cvg.arq_life_ms; a
	 * repeat is not delivered twice. On an endpoint served with ep_q1. */
	ONRP_NODE_QOS_1,
};

/* A message for one of the app's endpoints. */
struct onrp_node_msg {
	uint16_t ep;
	uint32_t from;       /* Long RD ID (ONRP_NODE_BACKEND: the backend) */
	const uint8_t *data; /* valid during the hook */
	size_t len;
	int16_t rssi_dbm;
	uint8_t hops;        /* Hop-count it came with */
	uint8_t qos;         /* enum onrp_node_qos it was sent with */
	bool broadcast;      /* sent to all (onrp_node_send_all()) */
};

/* One the app sends; a before_send may replace data and len. */
struct onrp_node_out {
	uint32_t to;
	uint16_t ep;
	uint8_t qos;         /* enum onrp_node_qos */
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

/* Every member optional (NULL: the node's default). doc/developer/node.org.
 * before_start, before_stop and before_send run in the thread that called
 * the function; every other hook in the node's own thread (Zephyr), never
 * in the radio's. before_parent, before_child, airtime and the join's
 * come with the MAC's own questions (4.5n). */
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
	/* Joining (CONFIG_ONRP_NODE_JOIN, <onrp/node_join.h>): may it join
	 * now (the caller's thread); how a join ended — 0 joined, -ETIMEDOUT
	 * no network took it, -EACCES refused, -ECANCELED stopped, else an
	 * error. */
	int (*before_join)(void *user);
	void (*joined)(void *user, int result);
	/* Every MAC indication, for logs and diagnostics; the octets of a
	 * PDU or an SDU are not kept (rx.pdu, data.sdu NULL). */
	void (*event)(void *user, const struct onrp_mac_ind *ind);
	/* The software update (TS 103 874-4, doc/developer/node.org): its
	 * progress — started, every 10 %, complete, failed, skipped (not
	 * this device's); take_update: take the file in the store into use
	 * now (the control element allows it, the file is this device's and
	 * checked; on Zephyr with CONFIG_ONRP_NODE_UPDATE the node does it
	 * itself and the hook only hears it). A data item of the network's
	 * configuration data (CDD) came, changed or went (data NULL), the
	 * update's control too. */
	void (*update)(void *user, const struct onrp_ota_evt *e);
	void (*take_update)(void *user, const struct onrp_ota_evt *e);
	void (*cdd)(void *user, uint16_t ep, const uint8_t *data, size_t len);
};

/* An endpoint the app serves, and the endpoint its QoS 1 messages travel
 * on (a flow of its own with the standard's ARQ, rule Q1; 0: QoS 0
 * only). The app sees `ep` both ways. */
struct onrp_node_ep {
	uint16_t ep;
	uint16_t ep_q1;
};

struct onrp_node_cfg {
	enum onrp_node_role role;
	bool may_route;              /* member */
	bool power_constrained;      /* member: Power Const (-4 6.4.2.4) */
	uint32_t long_id;            /* own Long RD ID (Zephyr, 0: the temporary one) */
	uint32_t network_id;         /* Zephyr: the radio's, the build's network */
	uint8_t hw_model;            /* joining: the device's model (its backend's table) */
	uint16_t channel;            /* 0: the settings' radio.channel */
	const struct onrp_mac_cfg *settings; /* NULL: the build's */
	const struct onrp_node_ep *endpoints;
	uint8_t n_endpoints;
	const struct onrp_node_hooks *hooks;
	void *user;
	/* The update (5.4): the product's UUID (16 octets, NULL: none — no
	 * file is this device's) and its model (hw_model above); the store
	 * of its update file (NULL: none yet, onrp_node_update_store()); the
	 * version it runs (NULL: not known) — a file of it is not taken again. */
	const uint8_t *vendor;
	const struct onrp_ota_store *update_store;
	const struct onrp_ota_version *runs;
};

#include <onrp/node_env.h>

/* The fields are the node's; read them through the functions below. */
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
	uint32_t ignore_ft; /* development: onrp_node_ignore_ft() */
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

/* What the app reads (onrp_node_status()). */
struct onrp_node_status {
	enum onrp_node_role role;
	bool running;
	bool linked;         /* a member has its link; a join's is none (pledge) */
	bool pledge;         /* it joins (or started by onrp_node_start_pledge()) */
	bool routing;
	uint32_t long_id;
	uint32_t network_id;
	uint32_t parent;     /* its Long RD ID, 0: none */
	uint16_t channel;    /* the parent's (member), its cell's (sink) */
	uint8_t cost;        /* the parent's route cost (255: none) */
	uint8_t children;
};

/* Set up (nothing on air); env runs it. 0, -EINVAL, -ENOTSUP (may_route
 * without CONFIG_ONRP_NODE_ROUTING). */
int onrp_node_init_env(struct onrp_node *n, const struct onrp_node_cfg *cfg,
		       const struct onrp_node_env *env);
/* Run / stop; what it keeps stays for the next start. */
int onrp_node_start(struct onrp_node *n);
int onrp_node_stop(struct onrp_node *n);
/* A member: start as a pledge (plan 4.3b) — without MAC keys and Power
 * Const, on a join link that carries the CoJP endpoint only, at an FT
 * that announces joining in one of the networks s names (NULL: its own).
 * The next onrp_node_start() starts it with its keys again. */
int onrp_node_start_pledge(struct onrp_node *n, const struct onrp_mac_pledge_search *s);
/* The sink: joining open for `seconds` (ONRP_MAC_JOIN_UNTIL_CLOSED: until
 * closed), 0 closes (rule J2; its routers follow, 4.5d-2). Kept across a
 * stop and start. -EINVAL not the sink. */
int onrp_node_join_open(struct onrp_node *n, uint32_t seconds);
/* While stopped: a member or the sink, from the next start; the
 * instance and the data service start anew. -EBUSY running, -EINVAL a
 * sink that may route. */
int onrp_node_role_set(struct onrp_node *n, enum onrp_node_role role);
/* A message to `to` (ONRP_NODE_BACKEND, or at a sink a member): a
 * handle (> 0) for the sent hook, or < 0 (-EAGAIN no link now — QoS 1
 * waits for one instead, but not while the node joins —, -EPERM a
 * before_send refused, -EMSGSIZE, -ENOBUFS, -ENOTSUP QoS 1 on an endpoint
 * without ep_q1). The sent hook: QoS 0, its link took it; QoS 1, the far
 * end confirmed it (the sink, the gateway's radio, for a message to the
 * backend) — or not within cvg.arq_life_ms, or a join started. */
int onrp_node_send(struct onrp_node *n, uint32_t to, uint16_t ep, enum onrp_node_qos qos,
		   const void *data, size_t len);
int onrp_node_status(struct onrp_node *n, struct onrp_node_status *st);
/* While stopped: a new Long RD ID and Network ID (0: unchanged), from
 * the next start; the data service starts anew. -EBUSY running. */
int onrp_node_identity_set(struct onrp_node *n, uint32_t long_id, uint32_t network_id);
/* New settings (onrp_mac_cfg_validate(); *why the reason), to the
 * running instances at once (onrp_mac_config_set()), and kept across a
 * restart (Zephyr: "mac/cfg", what differs from the build). */
int onrp_node_settings_set(struct onrp_node *n, const struct onrp_mac_cfg *cfg, const char **why);
/* MAC keys (S1, K2) by Key Index 0..3, up to two pairs, kept across
 * restarts. Set: a pair opened from now on — it replaces the one under
 * its index, else the one not sealing (the first pair seals). Use: seal
 * with it from now on (-ENOENT). Drop: forget one (-EBUSY the sealing
 * one). Clear: forget all, while stopped (-EBUSY running). */
int onrp_node_keys_set(struct onrp_node *n, uint8_t index, const uint8_t cipher[16],
		       const uint8_t integrity[16]);
int onrp_node_keys_use(struct onrp_node *n, uint8_t index);
int onrp_node_keys_drop(struct onrp_node *n, uint8_t index);
int onrp_node_keys_clear(struct onrp_node *n);
/* The i-th pair (0, 1): its Key Index, whether it seals, and the key
 * check values (AES-128 of zeros, 3 octets; never the keys). -ENOENT. */
struct onrp_node_key_info {
	uint8_t index;
	bool seals;
	uint8_t kcv_cipher[3];
	uint8_t kcv_integrity[3];
};
int onrp_node_keys_info(struct onrp_node *n, unsigned int i, struct onrp_node_key_info *out);
/* The node's cell — the sink's, a router's — changes its channel without
 * a break (rule F1): to `channel`, 0: to the best other one of a scan it
 * runs now. Announced for mesh.channel_lead_s, then every child that
 * heard it changes with it. -EALREADY one is under way, -EINVAL no cell
 * runs. */
int onrp_node_channel_move(struct onrp_node *n, uint16_t channel);
/* A member's own cost (rule A1); kept across restarts. */
int onrp_node_cost_set(struct onrp_node *n, uint8_t cost);
/* Development (plan 4.5g): an FT (Long RD ID) the member never takes as
 * its parent — boards on one desk all hear each other; 0: none. Not kept
 * across restarts (the app's). */
int onrp_node_ignore_ft(struct onrp_node *n, uint32_t long_id);
/* A node its cell routed for, as the node kept it across a restart (rule
 * E1, onrp_mac_routed_for_set()): its environment's store gives it before
 * the start; onrp_node_routed_for() is what to keep (the kept hook). */
int onrp_node_routed_for_set(struct onrp_node *n, uint32_t long_id);
uint32_t onrp_node_routed_for(const struct onrp_node *n);
/* A member: Power Const in its Association Requests (-4 6.4.2.4), from
 * its next association. Why (a battery, say) is the app's. */
int onrp_node_power_constrained_set(struct onrp_node *n, bool on);

/* ---- To all: the broadcast window (plan 7.1b) --------------------------------- */

/* The cell of the sink or of a router gives its children one window, each
 * child told on its own, and sends a message to all into it once; a
 * router whose own window is open passes each on into it. Open: for every
 * child, also later ones (members NULL), or for the children named; close:
 * each child is told the end. -EINVAL no cell runs, -ENOSPC no room for a
 * window. */
int onrp_node_win_open(struct onrp_node *n, const uint32_t *members, size_t count);
int onrp_node_win_close(struct onrp_node *n);
/* Its cell's window (children told of it / in it, waiting, sent) and, a
 * member, whether it listens in its parent's (<onrp/mac/win.h>). */
int onrp_node_win_status(struct onrp_node *n, struct onrp_mac_win_status *st);
/* The sink: a message to all on `ep` (QoS 0) — a handle (> 0) for the sent
 * hook (delivered: it went out into the window), or < 0: -EAGAIN no window
 * open, -ENOBUFS its queue is full (the next sent hook makes room),
 * -EMSGSIZE longer than onrp_node_send_all_max(), -EPERM a before_send
 * refused, -EINVAL not the sink. A member gets it in the data hook,
 * broadcast set, from ONRP_NODE_BACKEND. */
int onrp_node_send_all(struct onrp_node *n, uint16_t ep, const void *data, size_t len);
size_t onrp_node_send_all_max(struct onrp_node *n, uint16_t ep);

/* ---- Configuration data and the update (CDD, TS 103 874-4) ------------------- */

/* The sink: the data item of endpoint ep (len 0: removed) in the network's
 * configuration data — every node gets it hop by hop, each change with a
 * new number. -EINVAL not the sink, -ENOSPC too much (ONRP_CDD_DATA_MAX). */
int onrp_node_cdd_set(struct onrp_node *n, uint16_t ep, const void *data, size_t len);
/* The sink: the number the next change continues from (its master's
 * after a restart). */
int onrp_node_cdd_seq_set(struct onrp_node *n, uint8_t seq);
/* Any node: the item of ep it holds into buf — its length, -ENOENT none,
 * -ENOBUFS cap too small; *seq (may be NULL) the data's number, 0 none. */
int onrp_node_cdd_get(struct onrp_node *n, uint16_t ep, void *buf, size_t cap, uint8_t *seq);
/* The sink: the update's control (the OTA Control Element) — process,
 * image ID, length, action: 1 distribute, 2 take into use, 3 after the
 * delay, 0 stop. */
int onrp_node_update_control(struct onrp_node *n, const struct onrp_ota_ctl *ctl);
/* The store of the update file (the platform's), NULL none. */
int onrp_node_update_store(struct onrp_node *n, const struct onrp_ota_store *s);
/* The store holds a whole update file of `total` octets (the sink's from
 * its host; a node's after a restart): checked, then passed on. */
int onrp_node_update_hold(struct onrp_node *n, uint32_t total);
/* A read of the store that answered -EINPROGRESS is done (len or < 0). */
void onrp_node_update_read_done(struct onrp_node *n, int result);
int onrp_node_update_status(struct onrp_node *n, struct onrp_ota_status *st);

/* ---- The building blocks, for apps and tests that need them ------------------- */

/* The instances (NULL: the role has none). Outside the environment's
 * thread, only between onrp_node_lock() and onrp_node_unlock(). */
struct onrp_mac *onrp_node_pt(struct onrp_node *n);
struct onrp_mac *onrp_node_ft(struct onrp_node *n);
struct onrp_net *onrp_node_net(struct onrp_node *n);
void onrp_node_lock(struct onrp_node *n);
void onrp_node_unlock(struct onrp_node *n);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_H_ */
