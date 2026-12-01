// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_client — see join_client.h. The join thread: the queue from the
 * MAC and the shell / button, the pledge's timers, the end of a join.
 * What a successful join leaves behind: join_member.c.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/cvg/ep.h>
#include <onrp/mac/core.h>

#include "identity.h"
#include "join_client.h"
#include "join_priv.h"
#include "node_data.h"
#include "node_mac.h"

LOG_MODULE_REGISTER(join, CONFIG_APP_LOG_LEVEL);

enum { MSG_START, MSG_STOP, MSG_ASSOC_UP, MSG_ASSOC_DOWN, MSG_COJP };

struct msg {
	uint8_t kind;
	uint16_t len;
	uint8_t data[ONRP_COJP_MSG_MAX];
};

K_MSGQ_DEFINE(join_q, sizeof(struct msg), 3, 4);

static struct onrp_pledge pledge;
static struct onrp_pledge_cfg pcfg;
static uint8_t sk[IDENTITY_KEY_LEN], cred[IDENTITY_CRED_MAX], eui[IDENTITY_EUI64_LEN];
static struct join_membership pin;
static bool running; /* a join runs: the MAC is a pledge */
static bool started; /* the pledge sent message_1 */
static bool unsent;  /* the last message did not reach the MAC */
static uint8_t out[ONRP_COJP_MSG_MAX];

static uint32_t now_ms(void)
{
	return (uint32_t)k_uptime_get();
}

/* From the MAC (PHY event thread, work queue), the shell and the
 * button: one buffer, so one caller at a time. */
static void post(uint8_t kind, const uint8_t *data, size_t len)
{
	static struct msg m;
	static struct k_spinlock lock;
	k_spinlock_key_t key = k_spin_lock(&lock);

	m.kind = kind;
	m.len = (uint16_t)len;
	if (len > 0U) {
		memcpy(m.data, data, len);
	}
	int err = k_msgq_put(&join_q, &m, K_NO_WAIT);

	k_spin_unlock(&lock, key);
	if (err != 0) {
		LOG_WRN("queue full: a message dropped (the pledge's timer repeats it)");
	}
}

void join_client_on_assoc(bool up)
{
	if (running) {
		post(up ? MSG_ASSOC_UP : MSG_ASSOC_DOWN, NULL, 0);
	}
}

void join_client_on_cojp(const uint8_t *data, size_t len)
{
	if (running && len <= ONRP_COJP_MSG_MAX) {
		post(MSG_COJP, data, len);
	}
}

int join_client_start(void)
{
	if (running) {
		return -EALREADY;
	}
	post(MSG_START, NULL, 0);
	return 0;
}

void join_client_stop(void)
{
	post(MSG_STOP, NULL, 0);
}

static void send(size_t len)
{
	if (len == 0U) {
		return;
	}
	int h = node_data_send(ONRP_CVG_EP_COJP, out, len); /* a handle, or -errno */

	unsent = h < 0;
	if (unsent) {
		LOG_WRN("%s → %u octets not sent (%d)", onrp_pledge_state_str(onrp_pledge_state(&pledge)),
			(unsigned int)len, h);
	} else {
		LOG_INF("%s → %u octets", onrp_pledge_state_str(onrp_pledge_state(&pledge)),
			(unsigned int)len);
	}
}

/* The pledge's configuration: identity, pinned key, join.* (C2). */
static int load(void)
{
	const struct onrp_mac_cfg *c = node_mac_cfg();
	bool member = join_member_get(&pin);
	int n = identity_cred(cred, sizeof(cred));

	if (n < 0 || identity_private(sk) != 0 || !identity_rec_eui64(eui)) {
		return -ENOENT;
	}
	pcfg = (struct onrp_pledge_cfg){.sk = sk,
					.cred = cred,
					.cred_len = (size_t)n,
					.kid = eui,
					.kid_len = sizeof(eui),
					.pin_x = member ? pin.x : NULL,
					.pin_y = member ? pin.y : NULL,
					.hw_model = identity_hw_model(),
					.reply_ms = (uint32_t)c->join.reply_s * 1000U,
					.attempts = c->join.attempts};
	return 0;
}

static void begin(void)
{
	int err = load();

	if (err == 0) {
		(void)node_mac_stop();
		err = node_mac_long_id_set(0); /* the temporary one */
	}
	if (err == 0) {
		err = node_mac_start_pledge();
	}
	if (err) {
		LOG_ERR("join not started (%d)", err);
		memset(sk, 0, sizeof(sk));
		return;
	}
	running = true;
	started = false;
	LOG_INF("join: a pledge now, %s", pcfg.pin_x != NULL ? "only the pinned network"
							     : "the first network that answers");
}

/* The join ended: the pledge and the key wiped, the MAC as before. */
static void end(void)
{
	running = false;
	started = false;
	onrp_pledge_wipe(&pledge);
	memset(sk, 0, sizeof(sk));
	(void)node_mac_stop();
	join_member_resume();
}

static void on_msg(const struct msg *m)
{
	switch (m->kind) {
	case MSG_START:
		if (!running) {
			begin();
		}
		break;
	case MSG_STOP:
		if (running) {
			LOG_INF("join stopped");
			end();
		}
		break;
	case MSG_ASSOC_UP:
		if (running && (!started || unsent)) {
			size_t n = 0;

			/* a new run when the last message never left */
			started = onrp_pledge_start(&pledge, &pcfg, now_ms(), out, sizeof(out),
						    &n) == 0;
			send(n);
		}
		break;
	case MSG_COJP:
		if (running && started) {
			size_t n = 0;
			int64_t t0 = k_uptime_get();

			(void)onrp_pledge_rx(&pledge, m->data, m->len, now_ms(), out, sizeof(out),
					     &n);
			LOG_INF("← %u octets, %u ms", m->len, (unsigned int)(k_uptime_get() - t0));
			send(n);
		}
		break;
	default:
		break;
	}
}

/* After a message or a timer: did the join end? */
static void check(void)
{
	if (!running || !started) {
		return;
	}
	switch (onrp_pledge_state(&pledge)) {
	case ONRP_PLEDGE_JOINED:
		join_member_take(&pledge);
		running = false;
		started = false;
		onrp_pledge_wipe(&pledge);
		memset(sk, 0, sizeof(sk));
		break;
	case ONRP_PLEDGE_REFUSED:
		LOG_WRN("refused: %s (%s)",
			onrp_cojp_status_str(onrp_pledge_response(&pledge)->status),
			onrp_pledge_response(&pledge)->reason);
		end();
		break;
	case ONRP_PLEDGE_FAILED:
		LOG_WRN("join failed: %s (%d)",
			onrp_pledge_error(&pledge) == -EACCES ? "another network's join key"
			: onrp_pledge_error(&pledge) == -ETIMEDOUT ? "no answer"
								   : "error",
			onrp_pledge_error(&pledge));
		end();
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
		k_timeout_t wait = K_FOREVER;

		if (running && started) {
			int32_t d = (int32_t)(onrp_pledge_due(&pledge) - now_ms());

			wait = d > 0 ? K_MSEC(d) : K_NO_WAIT;
		}
		if (k_msgq_get(&join_q, &m, wait) == 0) {
			on_msg(&m);
		} else if (running && started) {
			size_t n = 0;

			(void)onrp_pledge_tick(&pledge, now_ms(), out, sizeof(out), &n);
			send(n);
		}
		check();
	}
}

K_THREAD_DEFINE(join_tid, CONFIG_ONRP_NODE_JOIN_STACK_SIZE, join_thread, NULL, NULL, NULL,
		K_PRIO_PREEMPT(10), 0, 0);

void join_client_info(struct join_client_info *info)
{
	struct join_membership mm;

	memset(info, 0, sizeof(*info));
	info->running = running;
	info->state = onrp_pledge_state(&pledge);
	info->err = onrp_pledge_error(&pledge);
	info->joined = join_member_get(&mm);
	if (info->joined) {
		info->network_id = mm.network_id;
		info->long_rd_id = mm.long_rd_id;
		join_member_fp(&mm, info->net_fp);
	}
	(void)k_thread_stack_space_get(join_tid, &info->stack_unused);
}
