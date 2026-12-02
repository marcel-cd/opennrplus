// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_client — see join_client.h. The join thread and its queue: what
 * the MAC, the shell and the button post, the pledge's and the search's
 * timers. One join itself: join_run.c; what a successful join leaves
 * behind: join_member.c.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "join_client.h"
#include "join_priv.h"

LOG_MODULE_REGISTER(join, CONFIG_APP_LOG_LEVEL);

enum { MSG_START, MSG_STOP, MSG_ASSOC_UP, MSG_ASSOC_DOWN, MSG_COJP, MSG_MEMBER };

struct msg {
	uint8_t kind;
	uint16_t len;
	uint8_t data[ONRP_COJP_MSG_MAX];
};

K_MSGQ_DEFINE(join_q, sizeof(struct msg), 3, 4);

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
	if (join_run_running()) {
		post(up ? MSG_ASSOC_UP : MSG_ASSOC_DOWN, NULL, 0);
	}
}

void join_client_on_cojp(const uint8_t *data, size_t len)
{
	if (join_run_running() && len <= ONRP_COJP_MSG_MAX) {
		post(MSG_COJP, data, len);
	}
}

void join_client_on_member_cojp(const uint8_t *data, size_t len)
{
	if (!join_run_running() && len <= ONRP_COJP_MSG_MAX) {
		post(MSG_MEMBER, data, len);
	}
}

int join_client_start(void)
{
	if (join_run_running()) {
		return -EALREADY;
	}
	post(MSG_START, NULL, 0);
	return 0;
}

void join_client_stop(void)
{
	post(MSG_STOP, NULL, 0);
}

static void on_msg(const struct msg *m)
{
	switch (m->kind) {
	case MSG_START:
		if (!join_run_running()) {
			join_run_start();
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
		join_member_on_cojp(m->data, m->len);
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
		k_timeout_t wait = d < 0 ? K_FOREVER : K_MSEC(d);

		if (k_msgq_get(&join_q, &m, wait) == 0) {
			on_msg(&m);
		} else {
			join_run_timer();
		}
		join_run_check();
	}
}

K_THREAD_DEFINE(join_tid, CONFIG_ONRP_NODE_JOIN_STACK_SIZE, join_thread, NULL, NULL, NULL,
		K_PRIO_PREEMPT(10), 0, 0);

void join_client_info(struct join_client_info *info)
{
	struct join_membership mm;

	memset(info, 0, sizeof(*info));
	join_run_info(info);
	info->joined = join_member_get(&mm);
	if (info->joined) {
		info->network_id = mm.network_id;
		info->long_rd_id = mm.long_rd_id;
		join_member_fp(&mm, info->net_fp);
	}
	(void)k_thread_stack_space_get(join_tid, &info->stack_unused);
}
