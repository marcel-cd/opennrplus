// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * An app node's hooks, as on Zephyr: the node posts each event, it waits
 * in the node's queue and runs at the node's next wake-up — the same
 * time, after what the radio does now — with the app's due work. Each
 * hook runs the engine's first (its events and measurements, eng_hooks.c),
 * then the app's; a hook that answers (before_*) is the app's if it has
 * one. A report to the backend counts as sent when the app hands it over.
 */

#include <string.h>

#include "eng_app.h"

#define AN(u)  (&app_nodes[((struct eng_node *)(u))->ix])
#define APP(u) (AN(u)->hooks)
#define USR(u) (AN(u)->user)

static int c_before_start(void *u)
{
	return APP(u)->before_start(USR(u));
}

static void c_started(void *u)
{
	APP(u)->started(USR(u));
}

static int c_before_stop(void *u)
{
	return APP(u)->before_stop(USR(u));
}

static void c_stopped(void *u, int why)
{
	APP(u)->stopped(USR(u), why);
}

static void c_link(void *u, enum onrp_node_link state)
{
	eng_hooks.link(u, state);
	if (APP(u)->link != NULL) {
		APP(u)->link(USR(u), state);
	}
}

static void c_parent(void *u, const struct onrp_node_parent *parent)
{
	eng_hooks.parent(u, parent);
	if (APP(u)->parent != NULL) {
		APP(u)->parent(USR(u), parent);
	}
}

static int c_before_route(void *u)
{
	return APP(u)->before_route != NULL ? APP(u)->before_route(USR(u)) : eng_hooks.before_route(u);
}

static void c_role(void *u, bool routing)
{
	eng_hooks.role(u, routing);
	if (APP(u)->role != NULL) {
		APP(u)->role(USR(u), routing);
	}
}

static int c_before_send(void *u, struct onrp_node_out *msg)
{
	struct eng_node *nd = u;
	int r = APP(u)->before_send != NULL ? APP(u)->before_send(USR(u), msg) : ONRP_NODE_GO;

	if (r == ONRP_NODE_GO && msg->to == ONRP_NODE_BACKEND) {
		nd->m.sent++;
	}
	return r;
}

static void c_sent(void *u, int handle, bool delivered)
{
	eng_hooks.sent(u, handle, delivered);
	if (APP(u)->sent != NULL) {
		APP(u)->sent(USR(u), handle, delivered);
	}
}

static void c_data(void *u, const struct onrp_node_msg *msg)
{
	eng_hooks.received(u, msg);
	if (APP(u)->received != NULL) {
		APP(u)->received(USR(u), msg);
	}
}

static void c_forwarded(void *u, uint32_t from, bool up)
{
	eng_hooks.forwarded(u, from, up);
	if (APP(u)->forwarded != NULL) {
		APP(u)->forwarded(USR(u), from, up);
	}
}

static void c_child(void *u, const struct onrp_node_child *child)
{
	APP(u)->child(USR(u), child);
}

static int c_before_join(void *u)
{
	return APP(u)->before_join(USR(u));
}

static void c_joined(void *u, int result)
{
	APP(u)->joined(USR(u), result);
}

static void c_event(void *u, const struct onrp_mac_ind *ind)
{
	APP(u)->event(USR(u), ind);
}

static void c_update(void *u, const struct onrp_ota_evt *e)
{
	APP(u)->update(USR(u), e);
}

static void c_take_update(void *u, const struct onrp_ota_evt *e)
{
	APP(u)->take_update(USR(u), e);
}

static void c_cdd(void *u, uint16_t ep, const uint8_t *data, size_t len)
{
	APP(u)->config_data(USR(u), ep, data, len);
}

/* The engine's hooks always (link, parent, role, sent, data, forwarded,
 * before_route, before_send); the others only where the app has one: no
 * hook is the node's default. */
void app_chain(struct app_node *an, const struct onrp_node_hooks *app, void *user)
{
	static const struct onrp_node_hooks none;
	const struct onrp_node_hooks *h = app != NULL ? app : &none;

	an->hooks = h;
	an->user = user;
	an->chain = (struct onrp_node_hooks){
		.before_start = h->before_start != NULL ? c_before_start : NULL,
		.started = h->started != NULL ? c_started : NULL,
		.before_stop = h->before_stop != NULL ? c_before_stop : NULL,
		.stopped = h->stopped != NULL ? c_stopped : NULL,
		.link = c_link,
		.parent = c_parent,
		.before_route = c_before_route,
		.role = c_role,
		.before_send = c_before_send,
		.sent = c_sent,
		.received = c_data,
		.forwarded = c_forwarded,
		.child = h->child != NULL ? c_child : NULL,
		.before_join = h->before_join != NULL ? c_before_join : NULL,
		.joined = h->joined != NULL ? c_joined : NULL,
		.event = h->event != NULL ? c_event : NULL,
		.update = h->update != NULL ? c_update : NULL,
		.take_update = h->take_update != NULL ? c_take_update : NULL,
		.config_data = h->config_data != NULL ? c_cdd : NULL,
	};
}

/* ---- The queue ---------------------------------------------------------------- */

void app_post(void *ctx, const struct onrp_node_evt *e)
{
	struct eng_node *nd = ctx;
	struct app_node *an = &app_nodes[nd->ix];
	unsigned int i = (an->head + an->n) % APP_QUEUE;

	if (an->n == APP_QUEUE) {
		an->dropped++; /* as the node's queue on Zephyr */
		return;
	}
	an->q[i] = *e;
	if (onrp_node_evt_has_msg(e)) {
		size_t len = e->msg.len < ONRP_NET_SDU_MAX ? e->msg.len : ONRP_NET_SDU_MAX;

		memcpy(an->buf[i], e->msg.data, len);
		an->q[i].msg.data = an->buf[i];
		an->q[i].msg.len = len;
	}
	if (an->n++ == 0U) {
		onrp_sim_wake_at(&eng.w, nd->ix, onrp_sim_now(&eng.w));
	}
}

void app_wake(void *user, int node)
{
	struct eng_node *nd = &eng.node[node];
	struct app_node *an = &app_nodes[node];

	(void)user;
	if (node < 0 || node >= eng.n || !nd->app || an->a == NULL) {
		return;
	}
	while (an->n > 0U) {
		onrp_node_evt_run(nd->dev, &an->q[an->head]); /* may post more */
		an->head = (uint8_t)((an->head + 1U) % APP_QUEUE);
		an->n--;
	}
	if (nd->on) {
		an->a->run(onrp_sim_now(&eng.w) / ONRP_PHY_TICKS_PER_MS);
	}
}
