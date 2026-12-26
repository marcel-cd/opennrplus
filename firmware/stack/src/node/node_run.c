// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node (doc/stack/node.org): running it — start, stop,
 * send, new settings, the status. Callable from any thread: each takes
 * the environment's lock; a before-hook runs first, in the caller's
 * thread, without it; the after-hooks go to the node's thread.
 */

#include <errno.h>

#include <onrp/cvg/ep.h>
#include <onrp/node.h>
#include <onrp/node_adv.h>
#include <onrp/sink.h>

#include "node_priv.h"

static bool member(const struct onrp_node *n)
{
	return n->cfg.role == ONRP_NODE_ROLE_NODE;
}

static bool before(int (*hook)(void *user), void *user)
{
	return hook == NULL || hook(user) == ONRP_NODE_GO;
}

static bool running(struct onrp_node *n)
{
	bool r;

	node_lock(n);
	r = n->running;
	node_unlock(n);
	return r;
}

static void post(struct onrp_node *n, enum onrp_node_evt_type type)
{
	const struct onrp_node_evt e = {.type = type};

	node_post(n, &e);
}

/* Locked: the instance for this start — a pledge's anew without keys and
 * Power Const, with the networks it searches (TS 103 636-4 5.1.4 at the
 * MAC); the first start after one anew with them again. */
static int prepare(struct onrp_node *n, bool pledge, const struct onrp_mac_pledge_search *s)
{
	bool was = n->pledge;
	int err = 0;

	n->pledge = pledge;
	if (pledge || was) {
		err = node_reinit(n); /* node_give() sees n->pledge */
	}
	if (err == 0 && pledge) {
		err = onrp_mac_pledge_set(n->pt, true);
		err = err ? err : onrp_mac_pledge_search_set(n->pt, s);
	}
	if (err == 0 && n->env.starting != NULL) {
		n->env.starting(n->env.ctx, n->cfg.role); /* the radio's profile */
	}
	return err;
}

static int start(struct onrp_node *n, bool pledge, const struct onrp_mac_pledge_search *s)
{
	const struct onrp_node_hooks *h = n != NULL ? n->cfg.hooks : NULL;
	struct onrp_mac *mac;
	int err;

	if (n == NULL || !n->attached || (pledge && !member(n))) {
		return -EINVAL;
	}
	if (running(n)) {
		return -EALREADY; /* nothing to decide */
	}
	if (h != NULL && !before(h->before_start, n->cfg.user)) {
		return -ECANCELED;
	}
	if (n->env.busy != NULL && n->env.busy(n->env.ctx)) {
		return -ECANCELED; /* the radio is not the node's now */
	}
	node_lock(n);
	mac = member(n) ? n->pt : n->ft;
	if (n->running) {
		err = -EALREADY;
	} else {
		err = prepare(n, pledge, s);
		if (err == 0 && pledge) { /* J1: none of it over the join's link */
			onrp_net_give_up(&n->net);
			node_arq(n); /* the sent hook */
		}
		err = err ? err : onrp_mac_start(mac);
		n->running = err == 0;
	}
	node_unlock(n);
	if (err == 0) {
		post(n, ONRP_NODE_EVT_STARTED);
		if (member(n)) {
			node_link(n, ONRP_NODE_LINK_SEARCHING);
		}
	}
	return err;
}

int onrp_node_start_plain(struct onrp_node *n)
{
	return start(n, false, NULL);
}

/* The join's part first (<onrp/node_env.h>): a device without a network
 * joins one instead. */
int onrp_node_start(struct onrp_node *n)
{
	const struct onrp_node_svc *svc = n != NULL && n->attached ? n->svc : NULL;

	if (svc != NULL && svc->start != NULL) {
		int r = svc->start(svc->ctx);

		if (r != 0) {
			return r < 0 ? r : 0;
		}
	}
	return start(n, false, NULL);
}

int onrp_node_start_pledge(struct onrp_node *n, const struct onrp_mac_pledge_search *s)
{
	static const struct onrp_mac_pledge_search own; /* its own network only */

	return start(n, true, s != NULL ? s : &own);
}

int onrp_node_stop(struct onrp_node *n)
{
	const struct onrp_node_svc *svc = n != NULL && n->attached ? n->svc : NULL;
	int err = onrp_node_stop_plain(n);

	/* The join's part: its tries and a running join end with the node. */
	if ((err == 0 || err == -EALREADY) && svc != NULL && svc->stop != NULL &&
	    svc->stop(svc->ctx)) {
		err = 0;
	}
	return err;
}

int onrp_node_stop_plain(struct onrp_node *n)
{
	const struct onrp_node_hooks *h = n != NULL ? n->cfg.hooks : NULL;
	bool was;

	if (n == NULL || !n->attached) {
		return -EINVAL;
	}
	if (!running(n)) {
		return -EALREADY;
	}
	if (h != NULL && !before(h->before_stop, n->cfg.user)) {
		return -ECANCELED;
	}
	node_lock(n);
	was = n->running;
	if (node_on(n->ft)) {
		(void)onrp_mac_stop(n->ft);
		onrp_net_on_mac_stop(&n->net, n->ft); /* its queue went with it */
	}
	if (node_on(n->pt)) {
		(void)onrp_mac_stop(n->pt);
		onrp_net_on_mac_stop(&n->net, n->pt);
	}
	n->running = false;
	n->linked = false;
	node_all_reset(n); /* messages to all on their way: not delivered */
	node_peer_reset(n); /* ... and those node to node waiting for the sink's word */
	node_unlock(n);
	if (!was) {
		return -EALREADY;
	}
	post(n, ONRP_NODE_EVT_STOPPED);
	if (member(n)) {
		node_link(n, ONRP_NODE_LINK_OFF);
	}
	return 0;
}

/* The number a message of `qos` on the endpoint `ep` travels under (Q1,
 * <onrp/cvg/ep.h>); 0: none. */
static uint16_t wire_ep(uint16_t ep, uint8_t qos)
{
	return qos == ONRP_NODE_QOS_0 ? ep : qos == ONRP_NODE_QOS_1 ? onrp_cvg_ep_q1(ep) : 0U;
}

int onrp_node_send(struct onrp_node *n, uint32_t to, uint16_t ep, enum onrp_node_qos qos,
		   const void *data, size_t len)
{
	const struct onrp_node_hooks *h;
	struct onrp_node_out out = {
		.to = to, .endpoint = ep, .qos = (uint8_t)qos, .data = data, .len = len,
	};
	uint16_t wire;
	int r;

	if (n == NULL || !n->attached) {
		return -EINVAL;
	}
	h = n->cfg.hooks;
	if (h != NULL && h->before_send != NULL && h->before_send(n->cfg.user, &out) != ONRP_NODE_GO) {
		return -EPERM;
	}
	wire = wire_ep(out.endpoint, out.qos);
	if (wire == 0U) {
		return -ENOTSUP;
	}
	node_lock(n);
	if (n->pledge && wire != ONRP_CVG_EP_COJP) {
		r = -EAGAIN; /* it joins: no network to send in yet (J1) */
	} else if (member(n) && out.to != ONRP_NODE_BACKEND) {
		/* To another node: through the sink (rule D2). */
		r = node_peer_send(n, out.to, out.endpoint, out.qos, out.data, out.len);
		node_arq(n);
	} else {
		r = onrp_net_send(&n->net, member(n) ? n->pt : n->ft, out.to, wire, out.data,
				  out.len);
		node_arq(n); /* QoS 1: its first wake-up */
	}
	node_unlock(n);
	return r;
}

int onrp_node_own_send(struct onrp_node *n, uint16_t ep, enum onrp_node_qos qos, const void *data,
		       size_t len)
{
	const uint16_t wire = wire_ep(ep, (uint8_t)qos);
	int r;

	if (n == NULL || !n->attached || n->pt == NULL) {
		return -EINVAL;
	}
	if (wire == 0U) {
		return -ENOTSUP;
	}
	node_lock(n);
	if (n->pledge || n->cfg.role != ONRP_NODE_ROLE_NODE) {
		r = -EAGAIN; /* it joins: no network to send in yet (J1) */
	} else {
		r = onrp_net_send(&n->net, n->pt, ONRP_NODE_BACKEND, wire, data, len);
		node_arq(n);
	}
	node_unlock(n);
	return r;
}

int onrp_sink_join_open(struct onrp_node *n, uint32_t seconds)
{
	int err;

	if (n == NULL || !n->attached || n->cfg.role != ONRP_NODE_ROLE_SINK) {
		return -EINVAL;
	}
	node_lock(n);
	err = onrp_mac_join_open(n->ft, seconds);
	node_unlock(n);
	return err;
}

int onrp_sink_join_send(struct onrp_node *n, uint32_t to, const void *data, size_t len)
{
	int r;

	if (n == NULL || data == NULL || len == 0U || !n->attached ||
	    n->cfg.role != ONRP_NODE_ROLE_SINK) {
		return -EINVAL;
	}
	node_lock(n);
	r = onrp_net_send_join(&n->net, n->ft, to, data, len);
	node_unlock(n);
	return r;
}

int onrp_node_settings_set(struct onrp_node *n, const struct onrp_mac_cfg *cfg, const char **why)
{
	struct onrp_mac_cfg c;
	int err;

	if (n == NULL || cfg == NULL || !n->attached) {
		return -EINVAL;
	}
	c = *cfg;
	if (n->cfg.channel != 0) {
		c.radio.channel = n->cfg.channel; /* the app's, over the settings' */
	}
	err = onrp_mac_cfg_validate(&c, why);
	if (err) {
		return err;
	}
	node_lock(n);
	n->settings = c;
	if (node_on(n->pt)) {
		err = onrp_mac_config_set(n->pt, &c);
	}
	if (err == 0 && node_on(n->ft)) {
		err = onrp_mac_config_set(n->ft, &c);
	}
	node_unlock(n);
	if (err == 0) {
		node_kept(n); /* the network's settings across a restart */
	}
	return err;
}

int onrp_node_status(struct onrp_node *n, struct onrp_node_status *st)
{
	struct onrp_mac_status ms;

	if (n == NULL || st == NULL || !n->attached) {
		return -EINVAL;
	}
	node_lock(n);
	*st = (struct onrp_node_status){
		.role = n->cfg.role,
		.running = n->running,
		.linked = n->linked && !n->pledge,
		.joining = n->pledge,
		.routing = member(n) && node_on(n->ft),
		.long_id = n->cfg.long_id,
		.network_id = onrp_phy_network_id(n->env.radio),
		.cost = 255,
	};
	if (member(n) && onrp_mac_status_get(n->pt, &ms) == 0 && n->linked) {
		st->parent = ms.ft_long_id;
		st->channel = ms.carrier;
		st->cost = ms.route_cost >= ONRP_MAC_ROUTE_COST_NONE ? 255 : (uint8_t)ms.route_cost;
	}
	if (node_on(n->ft) && onrp_mac_status_get(n->ft, &ms) == 0) {
		st->children = ms.children;
		st->channel = member(n) ? st->channel : ms.carrier;
	}
	node_unlock(n);
	return 0;
}
