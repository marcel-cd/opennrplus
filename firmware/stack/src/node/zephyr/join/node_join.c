// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's join (<onrp/node_join.h>): its thread and queue,
 * the calls, and its place on the node — the CoJP endpoint's messages and
 * the link come to it before the app (a service, <onrp/node_env.h>). One
 * join: node_join_run.c; by itself: node_join_auto.c, a member's way back
 * in: node_join_back.c; the membership: node_join_member.c; the join
 * server's updates: node_join_update.c, its key changes node_join_keys.c.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/cvg/ep.h>
#include <onrp/node_id.h>
#include <onrp/node_join.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>

#include "../node_zephyr_priv.h"
#include "node_join_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

enum { MSG_START, MSG_STOP, MSG_ASSOC_UP, MSG_COJP, MSG_MEMBER };

struct msg {
	uint8_t kind;
	uint16_t len;
	uint8_t data[ONRP_COJP_MSG_MAX];
};

K_MSGQ_DEFINE(join_q, sizeof(struct msg), 3, 4);

static struct onrp_node *node;

/* From the node's thread and any caller: one buffer, one at a time. */
static void post(uint8_t kind, const uint8_t *data, size_t len)
{
	static struct msg m;
	static struct k_spinlock lock;
	k_spinlock_key_t key = k_spin_lock(&lock);
	int err;

	m.kind = kind;
	m.len = (uint16_t)len;
	if (len > 0U) {
		memcpy(m.data, data, len);
	}
	err = k_msgq_put(&join_q, &m, K_NO_WAIT);
	k_spin_unlock(&lock, key);
	if (err != 0) {
		LOG_WRN("join: queue full, a message dropped (the pledge's timer repeats it)");
	}
}

/* The node's thread: its CoJP messages and its link. */
static void on_msg(void *ctx, const struct onrp_node_msg *m)
{
	ARG_UNUSED(ctx);
	if (m->len > ONRP_COJP_MSG_MAX) {
		return;
	}
	/* A pledge's join, else a member's message from the join server. */
	post(join_run_running() ? MSG_COJP : MSG_MEMBER, m->data, m->len);
}

static void on_link(void *ctx, enum onrp_node_link state)
{
	ARG_UNUSED(ctx);
	if (state == ONRP_NODE_LINK_UP && join_run_running()) {
		post(MSG_ASSOC_UP, NULL, 0);
	} else if (state == ONRP_NODE_LINK_UP) {
		node_join_back_linked(); /* its keys work */
	}
}

static const struct onrp_node_svc svc = {
	.ep = ONRP_CVG_EP_COJP,
	.msg = on_msg,
	.link = on_link,
	.unanswered = node_join_back_unanswered,
	.start = node_join_auto_start,
	.stop = node_join_auto_stop,
};

void join_ended(struct onrp_node *n, int result)
{
	const struct onrp_node_evt e = {.type = ONRP_NODE_EVT_JOINED, .joined = result};

	(void)node_join_back_ended(result);
	node_join_auto_ended(result);
	onrp_node_post(n, &e);
}

static void handle(const struct msg *m)
{
	switch (m->kind) {
	case MSG_START:
		if (!join_run_running()) {
			join_run_start(node);
		}
		break;
	case MSG_STOP:
		join_run_stop();
		break;
	case MSG_ASSOC_UP:
		join_run_on_assoc_up();
		break;
	case MSG_COJP:
		join_run_on_cojp(m->data, m->len);
		break;
	case MSG_MEMBER:
		join_member_on_cojp(node, m->data, m->len);
		break;
	default:
		break;
	}
}

static void join_thread(void *a, void *b, void *c)
{
	static struct msg m;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		int32_t d = join_run_wait_ms();
		int32_t kd = join_keys_wait_ms();
		k_timeout_t wait;

		d = d < 0 ? kd : kd < 0 ? d : MIN(d, kd);
		wait = d < 0 ? K_FOREVER : K_MSEC(d);
		if (k_msgq_get(&join_q, &m, wait) == 0) {
			handle(&m);
		} else {
			join_run_timer();
			join_keys_timer(node);
		}
		join_run_check();
	}
}

K_THREAD_DEFINE(onrp_node_join_tid, CONFIG_ONRP_NODE_JOIN_STACK_SIZE, join_thread, NULL, NULL,
		NULL, K_PRIO_PREEMPT(10), 0, 0);

int node_join_init(struct onrp_node *n)
{
	struct join_membership m;
	char fp[33];
	int err = join_store_init();

	node = n;
	node_join_auto_init(n);
	node_join_back_init(n);
	onrp_node_svc_set(n, &svc);
	join_keys_init(n); /* a pair left from a switch before the reset */
	if (join_store_get(&m)) {
		(void)onrp_node_identity_set(n, m.long_rd_id, m.network_id);
		join_member_fp(&m, fp);
		LOG_INF("member of network 0x%08x as Long RD ID 0x%04x, the network's key %s",
			m.network_id, m.long_rd_id, fp);
	} else {
		LOG_INF("no network joined");
	}
	return err;
}

int node_join_begin(struct onrp_node *n)
{
	const struct onrp_node_hooks *h = n != NULL ? n->cfg.hooks : NULL;

	if (n == NULL || n != node || n->cfg.role != ONRP_NODE_ROLE_NODE) {
		return -EINVAL;
	}
	if (join_run_running()) {
		return -EALREADY;
	}
	if (h != NULL && h->before_join != NULL && h->before_join(n->cfg.user) != ONRP_NODE_GO) {
		return -ECANCELED;
	}
	post(MSG_START, NULL, 0);
	return 0;
}

void node_join_end(void)
{
	post(MSG_STOP, NULL, 0);
}

int onrp_node_join(struct onrp_node *n)
{
	if (n != NULL && n == node) {
		node_join_auto_asked(); /* now, and the pauses from the first again */
	}
	return node_join_begin(n);
}

void onrp_node_join_stop(struct onrp_node *n)
{
	if (n != NULL && n == node) {
		node_join_auto_off(); /* no try by itself either */
		node_join_end();
	}
}

int onrp_node_leave(struct onrp_node *n)
{
	int err;

	if (n == NULL || n != node) {
		return -EINVAL;
	}
	if (join_run_running()) {
		return -EBUSY;
	}
	node_join_auto_off();
	(void)onrp_node_stop_plain(n);
	err = join_store_clear();
	(void)join_osc_clear();
	if (err == 0 || err == -ENOENT) {
		err = onrp_node_keys_clear(n); /* in flash too (the node's store) */
	}
	(void)onrp_node_identity_set(n, onrp_node_id_temp_long_id(), n->cfg.network_id);
	LOG_INF("left the network: keys, IDs and the pinned key forgotten");
	return err == -ENOENT ? 0 : err;
}

void onrp_node_join_info(struct onrp_node *n, struct onrp_node_join_info *out)
{
	struct join_membership m;

	ARG_UNUSED(n);
	memset(out, 0, sizeof(*out));
	join_run_info(out);
	out->retry_in_s = node_join_auto_next_s();
	out->joined = join_store_get(&m);
	if (out->joined) {
		out->network_id = m.network_id;
		out->long_id = m.long_rd_id;
		out->report_interval_s = m.report_interval_s;
		join_member_fp(&m, out->network_fingerprint);
	}
	(void)k_thread_stack_space_get(onrp_node_join_tid, &out->stack_unused);
}
