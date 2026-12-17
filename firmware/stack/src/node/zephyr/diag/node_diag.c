// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's diagnostics (node_own_priv.h; CONFIG_ONRP_NODE_DIAG,
 * doc/stack/diagnostics.org): the operator's DiagCommand turns them
 * on for a time; until then a round every interval — one onrp.diag.Report
 * per section to the backend. Here the window and the thread; a
 * round itself in node_diag_round.c. A round runs on this thread only, so
 * a round still going when the next tick comes takes that tick (the
 * semaphore counts one; impl.). A message waits for a free send buffer up
 * to half the interval; one not sent by then ends the round.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include "node_own_priv.h"

LOG_MODULE_REGISTER(onrp_diag, CONFIG_ONRP_NODE_LOG_LEVEL);

#define INTERVAL_MIN_S 10U
#define INTERVAL_MAX_S 3600U
#define SECONDS_MAX    86400U
#define STACK_SIZE     3072
#define PRIO           11

static K_SEM_DEFINE(wake, 0, 1);
static struct k_spinlock lock;
static int64_t until_ms; /* 0: off */
static uint32_t every_s = 60;
static bool restart;

static void on_tick(struct k_timer *t)
{
	ARG_UNUSED(t);
	k_sem_give(&wake);
}

K_TIMER_DEFINE(diag_timer, on_tick, NULL);

void node_diag_command(uint32_t seconds, uint32_t interval_s)
{
	uint32_t s = MIN(seconds, SECONDS_MAX);
	uint32_t iv = CLAMP(interval_s, INTERVAL_MIN_S, INTERVAL_MAX_S);

	K_SPINLOCK(&lock) {
		until_ms = s == 0U ? 0 : k_uptime_get() + (int64_t)s * 1000;
		every_s = iv;
		restart = true;
	}
	if (s == 0U) {
		k_timer_stop(&diag_timer);
		LOG_INF("diagnostics off");
		return;
	}
	LOG_INF("diagnostics for %u s, every %u s", s, iv);
	k_timer_start(&diag_timer, K_NO_WAIT, K_SECONDS(iv));
}

static void run(void *a, void *b, void *c)
{
	uint32_t seq = 0;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		bool on = false, ended = false;
		uint32_t iv = 60;

		(void)k_sem_take(&wake, K_FOREVER);
		K_SPINLOCK(&lock) {
			if (restart) {
				seq = 0;
				restart = false;
				node_diag_round_reset(); /* the first round full */
			}
			on = until_ms != 0 && k_uptime_get() < until_ms;
			ended = until_ms != 0 && !on;
			if (ended) {
				until_ms = 0;
			}
			iv = every_s;
		}
		if (ended) {
			k_timer_stop(&diag_timer);
			LOG_INF("diagnostics ended after %u round(s)", seq);
		}
		if (on) {
			(void)node_diag_round(++seq, iv);
		}
	}
}

K_THREAD_DEFINE(node_diag_tid, STACK_SIZE, run, NULL, NULL, NULL, PRIO, 0, 0);
