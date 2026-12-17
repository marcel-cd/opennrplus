// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: its hooks, in its own thread (doc/stack/node.org).
 * What the radio's context finds (node_ind.c) becomes an event; the
 * environment queues it for the node's thread (Zephyr) or runs it at once
 * (the simulator). Running it calls the hook and does what follows from
 * the app's answer — on the parent's word (rule E1) before_route, then
 * the FT started or stopped under the lock. The radio never waits for a
 * hook.
 */

#include <string.h>

#include <onrp/node.h>

#include <onrp/cvg/ep.h>

#include "node_priv.h"

void node_lock(struct onrp_node *n)
{
	if (n->env.lock != NULL) {
		n->env.lock(n->env.ctx);
	}
}

void node_unlock(struct onrp_node *n)
{
	if (n->env.unlock != NULL) {
		n->env.unlock(n->env.ctx);
	}
}

void node_kept(struct onrp_node *n)
{
	if (n->env.kept != NULL) {
		n->env.kept(n->env.ctx);
	}
}

void node_post(struct onrp_node *n, const struct onrp_node_evt *e)
{
	if (n->env.post != NULL) {
		n->env.post(n->env.ctx, e);
	} else {
		onrp_node_evt_run(n, e);
	}
}

void onrp_node_post(struct onrp_node *n, const struct onrp_node_evt *e)
{
	if (n != NULL && e != NULL) {
		node_post(n, e);
	}
}

void onrp_node_svc_set(struct onrp_node *n, const struct onrp_node_svc *svc)
{
	if (n != NULL) {
		n->svc = svc;
		node_svc_ep(n, svc != NULL ? svc->ep : 0U);
	}
}

void node_link(struct onrp_node *n, enum onrp_node_link state)
{
	const struct onrp_node_evt e = {
		.type = ONRP_NODE_EVT_LINK,
		.join = n->pledge && (state == ONRP_NODE_LINK_UP || state == ONRP_NODE_LINK_LOST),
		.link = state,
	};

	node_post(n, &e);
}

/* What its cell routed for (E1, onrp_mac_routed_for()), kept across a
 * restart: written on the node's thread when it changes — a first child
 * of its cell, the role given back for lack of children. */
static void routed_kept(struct onrp_node *n)
{
	uint32_t id;
	bool changed;

	node_lock(n);
	id = onrp_mac_routed_for(n->pt);
	changed = id != n->routed_for;
	n->routed_for = id;
	node_unlock(n);
	if (changed) {
		node_kept(n);
	}
}

/* The parent's word (E1): unless before_route declines, the FT starts
 * (or stops when the word ends); the role hook says what became of it. */
static void route(struct onrp_node *n, bool on)
{
	const struct onrp_node_hooks *h = n->cfg.hooks;
	void *u = n->cfg.user;
	int err;

	if (!n->cfg.may_route) {
		return;
	}
	if (on && h != NULL && h->before_route != NULL && h->before_route(u) != ONRP_NODE_GO) {
		return; /* declined: the appointment lapses (E1) */
	}
	node_lock(n);
	if (on == node_on(n->ft) || (on && !n->running)) {
		node_unlock(n);
		return;
	}
	err = on ? onrp_mac_start(n->ft) : onrp_mac_stop(n->ft);
	if (!on) {
		onrp_net_on_mac_stop(&n->net, n->ft); /* its queue went with it */
	}
	node_unlock(n);
	routed_kept(n);
	if (err == 0 && h != NULL && h->role != NULL) {
		h->role(u, on);
	}
}

void onrp_node_evt_run(struct onrp_node *n, const struct onrp_node_evt *e)
{
	const struct onrp_node_hooks *h = n != NULL && e != NULL ? n->cfg.hooks : NULL;
	void *u = n != NULL ? n->cfg.user : NULL;

	const struct onrp_node_svc *svc = n != NULL ? n->svc : NULL;

	if (e != NULL && e->type == ONRP_NODE_EVT_ROUTE) {
		route(n, e->route);
		return;
	}
	if (e != NULL && e->type == ONRP_NODE_EVT_UNANSWERED) {
		if (svc != NULL && svc->unanswered != NULL) {
			svc->unanswered(svc->ctx, e->unanswered);
		}
		return;
	}
	if (e != NULL && e->type == ONRP_NODE_EVT_CDD && e->msg.endpoint == ONRP_CVG_EP_CFG) {
		const char *why;

		/* The network's settings: the stack's item, not the
		 * app's; here, outside the MAC's indication. */
		(void)node_cfg_take(n, e->msg.len != 0U ? e->msg.data : NULL, e->msg.len, &why);
		return;
	}
	if (e != NULL && e->type == ONRP_NODE_EVT_CHILD && e->child.event == ONRP_NODE_CHILD_CAME &&
	    n->pt != NULL) {
		if (n->routed_for == 0U) {
			(void)onrp_mac_routed_for_set(n->pt, e->child.long_id); /* at once, kept */
		}
		routed_kept(n);
	}
	/* The stack's service first: its endpoint is not the app's. */
	if (svc != NULL && e->type == ONRP_NODE_EVT_DATA && e->msg.endpoint == svc->ep) {
		svc->msg(svc->ctx, &e->msg);
		return;
	}
	if (svc != NULL && e->type == ONRP_NODE_EVT_LINK && svc->link != NULL) {
		svc->link(svc->ctx, e->link);
	}
	/* J1: the link of the node's own join carries the join only; the app
	 * hears of its link once it has one. (A join client of the app's own,
	 * onrp_node_start_pledge(), hears this one too.) */
	if (h == NULL || (svc != NULL && e->join)) {
		return;
	}
	switch (e->type) {
	case ONRP_NODE_EVT_STARTED:
		if (h->started != NULL) {
			h->started(u);
		}
		break;
	case ONRP_NODE_EVT_STOPPED:
		if (h->stopped != NULL) {
			h->stopped(u, 0);
		}
		break;
	case ONRP_NODE_EVT_LINK:
		if (h->link != NULL) {
			h->link(u, e->link);
		}
		break;
	case ONRP_NODE_EVT_PARENT:
		if (h->parent != NULL) {
			h->parent(u, &e->parent);
		}
		break;
	case ONRP_NODE_EVT_SENT:
		if (h->sent != NULL) {
			h->sent(u, e->sent.handle, e->sent.delivered);
		}
		break;
	case ONRP_NODE_EVT_DATA:
		if (h->received != NULL) {
			h->received(u, &e->msg); /* its data: the environment's copy */
		}
		break;
	case ONRP_NODE_EVT_FORWARDED:
		if (h->forwarded != NULL) {
			h->forwarded(u, e->fwd.from, e->fwd.up);
		}
		break;
	case ONRP_NODE_EVT_CHILD:
		if (h->child != NULL) {
			h->child(u, &e->child);
		}
		break;
	case ONRP_NODE_EVT_MAC:
		if (h->event != NULL) {
			h->event(u, &e->mac);
		}
		break;
	case ONRP_NODE_EVT_JOINED:
		if (h->joined != NULL) {
			h->joined(u, e->joined);
		}
		break;
	case ONRP_NODE_EVT_UPDATE:
		if (e->update.type == ONRP_OTA_EVT_TAKE && h->take_update != NULL) {
			h->take_update(u, &e->update); /* 5.4: take it into use */
		} else if (e->update.type != ONRP_OTA_EVT_TAKE && h->update != NULL) {
			h->update(u, &e->update);
		}
		break;
	case ONRP_NODE_EVT_CDD:
		if (h->config_data != NULL) {
			h->config_data(u, e->msg.endpoint, e->msg.len != 0 ? e->msg.data : NULL, e->msg.len);
		}
		break;
	default:
		break;
	}
}
