// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node (doc/stack/node.org): its instances and identity.
 *
 *  - Instances by role: a member a PT on the radio; one that may route
 *    also an FT, both on the radio multiplexer, the FT following the PT
 *    (rule T3) and started on its parent's word (E1, node_evt.c); a sink
 *    an FT on the radio. The data service on top (a router's: both).
 *  - Given to every instance it sets up: the key pairs by Key Index and
 *    the one that seals (S1, K2), Power Const, the own cost (A1) — what
 *    it keeps across restarts (node_state.c). An app sets them once.
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg/ep.h>
#include <onrp/mac/airtime.h>
#include <onrp/node.h>
#include <onrp/node_adv.h>
#include <onrp/util.h>

#include "node_priv.h"

static bool member(const struct onrp_node *n)
{
	return n->cfg.role == ONRP_NODE_ROLE_NODE;
}

void node_give(struct onrp_node *n, struct onrp_mac *mac)
{
	/* A pledge joins without keys and without Power Const. */
	for (unsigned int i = 0; !n->pledge && i < ONRP_ARRAY_SIZE(n->key); i++) {
		if (n->key[i].valid) {
			(void)onrp_mac_keys_add(mac, n->key[i].index, n->key[i].cipher,
						n->key[i].integrity);
		}
	}
	if (n->seal >= 0 && !n->pledge) {
		(void)onrp_mac_keys_use(mac, n->key[n->seal].index);
	}
	if (mac == n->pt) {
		(void)onrp_mac_power_constrained_set(mac, n->cfg.power_constrained && !n->pledge);
		(void)onrp_mac_search_on_set(mac, !n->cfg.power_constrained);
		(void)onrp_mac_own_cost_set(mac, n->own_cost);
		(void)onrp_mac_routed_for_set(mac, n->routed_for);
		(void)onrp_mac_pt_ignore_set(mac, n->ignore_ft);
	}
	if (mac == n->ft) {
		node_svc_xfer(n, mac); /* the update's transfer TBs */
	}
}

/* A random first CVG sequence number (-5 6.1) for its flows: after a
 * restart ours do not look like repeats to a peer that kept its flow — a
 * sink keeps those of a node behind a router (only a child's association
 * at the sink itself clears them). Once its instance is there, before the
 * start: a node's first message is queued before it (its info at boot). */
static void seed(struct onrp_node *n)
{
	const struct onrp_mac *mac = member(n) ? n->pt : n->ft;

	if (mac != NULL && mac->env != NULL) {
		onrp_net_sn_seed(&n->net, mac->env->random(mac->env->ctx));
	}
}

/* The data service on the instances (anew: flows, buffers). */
static void net_init(struct onrp_node *n)
{
	onrp_net_init(&n->net, n->cfg.long_id, !member(n), n->eps, n->n_eps, NULL);
	n->arq_due = 0;
	if (member(n) && n->cfg.may_route) {
		onrp_net_router_set(&n->net, n->pt, n->ft);
	}
	seed(n);
	node_svc_init(n); /* CDD with the role and identity (node_svc.c) */
}

_Static_assert(2U * ONRP_NODE_ENDPOINTS_MAX + ONRP_NODE_EP_STACK <= ONRP_NET_EP_MAX, "the endpoints");
/* The public names' values (<onrp/node_types.h>) are the layers' own. */
_Static_assert(ONRP_NODE_BACKEND == ONRP_MAC_LONG_ID_BACKEND &&
	       ONRP_NODE_ENDPOINT_APP == ONRP_CVG_EP_APP, "one value each");

static int attach(struct onrp_node *n)
{
	const struct onrp_node_env *e = &n->env;
	uint32_t id = n->cfg.long_id;
	int err;

	if (!member(n)) {
		err = e->attach(e->ctx, 0, n->ft, e->radio, ONRP_MAC_ROLE_FT, id, &n->settings);
	} else if (!n->cfg.may_route) {
		err = e->attach(e->ctx, 0, n->pt, e->radio, ONRP_MAC_ROLE_PT, id, &n->settings);
	} else {
#if ONRP_NODE_MACS > 1
		onrp_phy_mux_init(&n->mux, e->radio);
		onrp_phy_mux_lock_set(&n->mux, e->mux_lock, e->mux_unlock);
		err = e->attach(e->ctx, 0, n->pt, onrp_phy_mux_user(&n->mux, 0), ONRP_MAC_ROLE_PT,
				id, &n->settings);
		if (err == 0) {
			err = e->attach(e->ctx, 1, n->ft, onrp_phy_mux_user(&n->mux, 1),
					ONRP_MAC_ROLE_FT, id, &n->settings);
		}
		if (err == 0) {
			err = onrp_mac_ft_follow(n->ft, n->pt); /* T3: its cell around its PT */
		}
#else
		err = -ENOTSUP; /* one instance: CONFIG_ONRP_NODE_ROUTING */
#endif
	}
	return err;
}

/* What an app has that declares no endpoint: its own. */
static const uint16_t app_eps[] = {ONRP_NODE_ENDPOINT_APP};

/* The build has no memory for the role (<onrp/node.h>). */
static bool no_memory(enum onrp_node_role role, bool may_route)
{
	return (may_route && ONRP_NODE_MACS < 2U) || (role == ONRP_NODE_ROLE_SINK && !ONRP_NODE_CELL) ||
	       (role != ONRP_NODE_ROLE_SINK && !ONRP_NODE_MEMBER);
}

/* Its instances by role, each with its role's memory (<onrp/node.h>): a
 * sink's FT, a member's PT, a router's FT. */
static void instances(struct onrp_node *n, const struct onrp_node_cfg *cfg)
{
#if ONRP_NODE_CELL
	struct onrp_mac_ft_state *cell = &n->cell;
#else
	struct onrp_mac_ft_state *cell = NULL;
#endif
#if ONRP_NODE_MEMBER
	struct onrp_mac_pt_state *link = &n->link;
#else
	struct onrp_mac_pt_state *link = NULL;
#endif

	n->pt = NULL;
	n->ft = NULL;
	if (cfg->role == ONRP_NODE_ROLE_SINK) {
		n->ft = &n->mac[0];
		onrp_mac_mem_set(n->ft, cell, NULL);
		return;
	}
	n->pt = &n->mac[0];
	onrp_mac_mem_set(n->pt, NULL, link);
	if (cfg->may_route) {
		n->ft = &n->mac[ONRP_NODE_MACS - 1U];
		onrp_mac_mem_set(n->ft, cell, NULL);
	}
}

int onrp_node_init_env(struct onrp_node *n, const struct onrp_node_cfg *cfg,
		       const struct onrp_node_env *env)
{
	if (n == NULL || cfg == NULL || env == NULL || env->attach == NULL || env->radio == NULL ||
	    (cfg->endpoint_count != 0 && cfg->endpoints == NULL) ||
	    (cfg->role == ONRP_NODE_ROLE_SINK && cfg->may_route)) {
		return -EINVAL;
	}
	if (no_memory(cfg->role, cfg->may_route)) {
		return -ENOTSUP;
	}
	memset(n, 0, sizeof(*n));
	/* Every parent gives the same links: before the settings, whose
	 * airtime values go by the profiles' ids. */
	onrp_airtime_standard();
	instances(n, cfg);
	n->cfg = *cfg;
	if (n->cfg.endpoints == NULL) {
		n->cfg.endpoints = app_eps;
		n->cfg.endpoint_count = ONRP_ARRAY_SIZE(app_eps);
	}
	cfg = &n->cfg;
	n->env = *env;
	n->seal = -1;
	if (cfg->settings != NULL) {
		n->settings = *cfg->settings;
	} else {
		onrp_mac_cfg_defaults(&n->settings);
	}
	if (cfg->channel != 0) {
		n->settings.radio.channel = cfg->channel;
	}
	/* Each endpoint, and the number its QoS 1 messages travel under
	 * (Q1, <onrp/cvg/ep.h>): an app's take two, so its limit is half the
	 * room; one of OpenNR+'s own without QoS 1 (a sink's) takes one. A
	 * number that is another's QoS 1 number (an odd one) is refused. */
	n->n_eps = 0;
	for (uint8_t i = 0; i < cfg->endpoint_count; i++) {
		const uint16_t ep = cfg->endpoints[i];
		const uint16_t q1 = onrp_cvg_ep_q1(ep);

		if (onrp_cvg_ep_of_q1(ep) != 0U ||
		    n->n_eps + (q1 != 0U ? 2U : 1U) > 2U * ONRP_NODE_ENDPOINTS_MAX) {
			return -EINVAL;
		}
		n->eps[n->n_eps++] = (struct onrp_net_ep){.ep = ep};
		if (q1 != 0U) {
			n->eps[n->n_eps++] = (struct onrp_net_ep){.ep = q1, .arq = true};
		}
	}
	/* The stack's own: CDD and the update (hop by hop, node_svc.c). */
	n->eps[n->n_eps++] = (struct onrp_net_ep){.ep = ONRP_CVG_EP_CDD_REQ};
	n->eps[n->n_eps++] = (struct onrp_net_ep){.ep = ONRP_CVG_EP_CDD_RESP};
	n->eps[n->n_eps++] = (struct onrp_net_ep){.ep = ONRP_CVG_EP_OTA};
	/* A member's update report to the backend; the sink passes it up. */
	n->eps[n->n_eps++] = (struct onrp_net_ep){.ep = ONRP_CVG_EP_UPDATE_REPORT};
	n->eps[n->n_eps++] = (struct onrp_net_ep){.ep = ONRP_CVG_EP_ALL}; /* node_all.c */
	/* Node to node (node_peer.c): up to the sink and down from it. */
	n->eps[n->n_eps++] = (struct onrp_net_ep){.ep = ONRP_CVG_EP_PEER};
	n->eps[n->n_eps++] = (struct onrp_net_ep){.ep = ONRP_CVG_EP_PEER_Q1, .arq = true};
	net_init(n);
	node_svc_update_init(n);

	int err = attach(n);

	if (err == 0 && n->pt != NULL) {
		node_give(n, n->pt);
	}
	if (err == 0 && n->ft != NULL) {
		node_give(n, n->ft);
	}
	n->attached = err == 0;
	if (n->attached) {
		seed(n); /* its instances there now */
	}
	return err;
}

int onrp_node_identity_set(struct onrp_node *n, uint32_t long_id, uint32_t network_id)
{
	int err = 0;

	if (n == NULL || !n->attached) {
		return -EINVAL;
	}
	node_lock(n);
	if (n->running) {
		err = -EBUSY;
	} else if (network_id != 0) {
		err = onrp_phy_network_id_set(n->env.radio, network_id);
	}
	if (err == 0 && long_id != 0 && long_id != n->cfg.long_id) {
		n->cfg.long_id = long_id;
		err = node_reinit(n);
		net_init(n);
	}
	node_unlock(n);
	return err;
}

int onrp_node_role_set(struct onrp_node *n, enum onrp_node_role role)
{
	int err = 0;

	if (n == NULL || !n->attached || (role == ONRP_NODE_ROLE_SINK && n->cfg.may_route)) {
		return -EINVAL;
	}
	if (no_memory(role, false)) {
		return -ENOTSUP;
	}
	node_lock(n);
	if (n->running) {
		err = -EBUSY;
	} else if (role != n->cfg.role) {
		/* One instance changes its role (a router has none to spare). */
		n->cfg.role = role;
		instances(n, &n->cfg);
		n->linked = false;
		n->pledge = false;
		err = node_reinit(n);
		net_init(n);
	}
	node_unlock(n);
	return err;
}

/* One of the stack's own endpoints beside the app's; arq: its messages
 * are confirmed by the far end (rule Q1). */
static void own_ep(struct onrp_node *n, uint16_t ep, bool arq)
{
	if (ep == 0U || !n->attached) {
		return;
	}
	node_lock(n);
	for (uint8_t i = 0; i < n->n_eps; i++) {
		if (n->eps[i].ep == ep) {
			ep = 0U; /* the app declared it too */
		}
	}
	if (ep != 0U && !n->running && n->n_eps < ONRP_ARRAY_SIZE(n->eps)) {
		n->eps[n->n_eps++] = (struct onrp_net_ep){.ep = ep, .arq = arq};
		net_init(n);
	}
	node_unlock(n);
}

void node_svc_ep(struct onrp_node *n, uint16_t ep)
{
	own_ep(n, ep, false);
}

void onrp_node_own_endpoint(struct onrp_node *n, uint16_t ep)
{
	if (n != NULL) {
		own_ep(n, ep, false);
		own_ep(n, onrp_cvg_ep_q1(ep), true);
	}
}

int node_reinit(struct onrp_node *n)
{
	uint32_t id = n->cfg.long_id;
	int err = 0;

	if (n->pt != NULL) {
		/* A member's way back in goes to the parent it had (K2). */
		uint32_t proven = onrp_mac_proven(n->pt);

		err = onrp_mac_init(n->pt, n->pt->env, ONRP_MAC_ROLE_PT, id, &n->settings);
		(void)onrp_mac_proven_set(n->pt, proven);
		node_give(n, n->pt);
	}
	if (err == 0 && n->ft != NULL) {
		err = onrp_mac_init(n->ft, n->ft->env, ONRP_MAC_ROLE_FT, id, &n->settings);
		node_give(n, n->ft);
	}
	if (err == 0 && n->pt != NULL && n->ft != NULL) {
		err = onrp_mac_ft_follow(n->ft, n->pt);
	}
	return err;
}

struct onrp_mac *onrp_node_pt(struct onrp_node *n)
{
	return n != NULL ? n->pt : NULL;
}

struct onrp_mac *onrp_node_ft(struct onrp_node *n)
{
	return n != NULL ? n->ft : NULL;
}

struct onrp_net *onrp_node_net(struct onrp_node *n)
{
	return n != NULL ? &n->net : NULL;
}

void onrp_node_lock(struct onrp_node *n)
{
	if (n != NULL) {
		node_lock(n);
	}
}

void onrp_node_unlock(struct onrp_node *n)
{
	if (n != NULL) {
		node_unlock(n);
	}
}
