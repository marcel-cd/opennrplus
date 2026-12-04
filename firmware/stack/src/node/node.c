// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node (plan 4.5n, doc/stack/node.org): set up, run, stop, send, and
 * what it keeps across restarts.
 *
 *  - Instances by role: a member a PT on the radio; one that may route
 *    also an FT, both on the radio multiplexer, the FT following the PT
 *    (rule T3) and started on its parent's word (E1, node_ind.c); a sink
 *    an FT on the radio. The data service on top (a router's: both).
 *  - Kept across restarts and given to every instance it sets up: the
 *    settings, the key pairs by Key Index and the one that seals (S1,
 *    K2), Power Const, the own cost (A1). An app sets them once.
 */

#include <errno.h>
#include <string.h>

#include <onrp/node.h>
#include <onrp/util.h>

#include "node_priv.h"

static bool member(const struct onrp_node *n)
{
	return n->cfg.role == ONRP_NODE_MEMBER;
}

/* What the node keeps, into one instance. */
void node_give(struct onrp_node *n, struct onrp_mac *mac)
{
	for (unsigned int i = 0; i < ONRP_ARRAY_SIZE(n->key); i++) {
		if (n->key[i].valid) {
			(void)onrp_mac_keys_add(mac, n->key[i].index, n->key[i].cipher,
						n->key[i].integrity);
		}
	}
	if (n->seal >= 0) {
		(void)onrp_mac_keys_use(mac, n->key[n->seal].index);
	}
	if (mac == &n->pt) {
		(void)onrp_mac_power_constrained_set(mac, n->cfg.power_constrained);
		(void)onrp_mac_own_cost_set(mac, n->own_cost);
	}
}

static int attach(struct onrp_node *n)
{
	const struct onrp_node_env *e = &n->env;
	uint32_t id = n->cfg.long_id;
	int err;

	if (!member(n)) {
		err = e->attach(e->ctx, 0, &n->ft, e->radio, ONRP_MAC_ROLE_FT, id, &n->settings);
		node_give(n, &n->ft);
		return err;
	}
	if (!n->cfg.may_route) {
		err = e->attach(e->ctx, 0, &n->pt, e->radio, ONRP_MAC_ROLE_PT, id, &n->settings);
		node_give(n, &n->pt);
		return err;
	}
	onrp_phy_mux_init(&n->mux, e->radio);
	err = e->attach(e->ctx, 0, &n->pt, onrp_phy_mux_user(&n->mux, 0), ONRP_MAC_ROLE_PT, id,
			&n->settings);
	if (err == 0) {
		err = e->attach(e->ctx, 1, &n->ft, onrp_phy_mux_user(&n->mux, 1), ONRP_MAC_ROLE_FT,
				id, &n->settings);
	}
	if (err == 0) {
		err = onrp_mac_ft_follow(&n->ft, &n->pt); /* T3: its cell around its PT */
	}
	node_give(n, &n->pt);
	node_give(n, &n->ft);
	onrp_net_router_set(&n->net, &n->pt, &n->ft);
	return err;
}

int onrp_node_init_env(struct onrp_node *n, const struct onrp_node_cfg *cfg,
		       const struct onrp_node_env *env)
{
	if (n == NULL || cfg == NULL || env == NULL || env->attach == NULL || env->radio == NULL ||
	    cfg->n_endpoints > ONRP_NODE_EP_MAX || (cfg->n_endpoints != 0 && cfg->endpoints == NULL)) {
		return -EINVAL;
	}
	memset(n, 0, sizeof(*n));
	n->cfg = *cfg;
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
	for (uint8_t i = 0; i < cfg->n_endpoints; i++) {
		n->eps[i].ep = cfg->endpoints[i].ep;
	}
	onrp_net_init(&n->net, cfg->long_id, !member(n), n->eps, cfg->n_endpoints, NULL);

	int err = attach(n);

	n->attached = err == 0;
	return err;
}

int onrp_node_start(struct onrp_node *n)
{
	const struct onrp_node_hooks *h = n != NULL ? n->cfg.hooks : NULL;
	int err;

	if (n == NULL || !n->attached) {
		return -EINVAL;
	}
	if (n->running) {
		return -EALREADY;
	}
	if (h != NULL && h->before_start != NULL && h->before_start(n->cfg.user) != ONRP_NODE_GO) {
		return -ECANCELED;
	}
	struct onrp_mac *mac = member(n) ? &n->pt : &n->ft;

	/* A random first CVG sequence number (-5 6.1): after a restart ours
	 * do not look like duplicates to a peer that kept its flow. */
	onrp_net_sn_seed(&n->net, mac->env->random(mac->env->ctx));
	err = onrp_mac_start(mac);
	if (err) {
		return err;
	}
	n->running = true;
	if (h != NULL && h->started != NULL) {
		h->started(n->cfg.user);
	}
	if (member(n)) {
		node_link(n, ONRP_NODE_LINK_SEARCHING);
	}
	return 0;
}

int onrp_node_stop(struct onrp_node *n)
{
	const struct onrp_node_hooks *h = n != NULL ? n->cfg.hooks : NULL;

	if (n == NULL || !n->running) {
		return -EALREADY;
	}
	if (h != NULL && h->before_stop != NULL && h->before_stop(n->cfg.user) != ONRP_NODE_GO) {
		return -ECANCELED;
	}
	if (n->ft.running) {
		(void)onrp_mac_stop(&n->ft);
	}
	if (n->pt.running) {
		(void)onrp_mac_stop(&n->pt);
	}
	n->running = false;
	n->linked = false;
	if (h != NULL && h->stopped != NULL) {
		h->stopped(n->cfg.user, 0);
	}
	if (member(n)) {
		node_link(n, ONRP_NODE_LINK_OFF);
	}
	return 0;
}

int onrp_node_send(struct onrp_node *n, uint32_t to, uint16_t ep, const void *data, size_t len)
{
	const struct onrp_node_hooks *h;
	struct onrp_node_out out = {.to = to, .ep = ep, .data = data, .len = len};

	if (n == NULL || !n->attached) {
		return -EINVAL;
	}
	h = n->cfg.hooks;
	if (h != NULL && h->before_send != NULL && h->before_send(n->cfg.user, &out) != ONRP_NODE_GO) {
		return -EPERM;
	}
	return onrp_net_send(&n->net, member(n) ? &n->pt : &n->ft, out.to, out.ep, out.data,
			     out.len);
}

struct onrp_mac *onrp_node_pt(struct onrp_node *n)
{
	return n != NULL && member(n) ? &n->pt : NULL;
}

struct onrp_mac *onrp_node_ft(struct onrp_node *n)
{
	return n != NULL && (!member(n) || n->cfg.may_route) ? &n->ft : NULL;
}

struct onrp_net *onrp_node_net(struct onrp_node *n)
{
	return n != NULL ? &n->net : NULL;
}
