// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Work items and timers of an app in the simulator (<zephyr/kernel.h>):
 * the pending ones in a list, each with its time on the simulator's
 * clock; the engine wakes the copy at the earliest (wake_at), and every
 * one due runs then, the earliest first, the one queued first among
 * equal times.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "app_priv.h"

/* Work items in a row at one time: more is one that queues itself again
 * at once, which would stop the clock. */
#define SAME_TIME_MAX 10000U

static struct k_work *pending;
static uint64_t seq;
static uint64_t asked = UINT64_MAX; /* the earliest wake-up asked for */

static void want(uint64_t due)
{
	if (due < asked) {
		asked = due;
		z_sim_host->wake_at(z_sim_host->ctx, due);
	}
}

static void take_out(struct k_work *w)
{
	for (struct k_work **p = &pending; *p != NULL; p = &(*p)->next) {
		if (*p == w) {
			*p = w->next;
			break;
		}
	}
	w->next = NULL;
	w->pending = false;
}

static void put(struct k_work *w, uint64_t due)
{
	if (w->pending) {
		take_out(w);
	}
	w->due = due;
	w->seq = seq++;
	w->pending = true;
	w->next = pending;
	pending = w;
	want(due);
}

static uint64_t after(k_timeout_t t)
{
	return z_sim_now() + (uint64_t)t.ms;
}

void k_work_init(struct k_work *work, k_work_handler_t handler)
{
	memset(work, 0, sizeof(*work));
	work->handler = handler;
}

void k_work_init_delayable(struct k_work_delayable *dwork, k_work_handler_t handler)
{
	k_work_init(&dwork->work, handler);
}

int k_work_submit(struct k_work *work)
{
	if (work->pending) {
		return 0;
	}
	put(work, z_sim_now());
	return 1;
}

int k_work_schedule(struct k_work_delayable *dwork, k_timeout_t delay)
{
	if (dwork->work.pending || delay.ms < 0) {
		return 0;
	}
	put(&dwork->work, after(delay));
	return 1;
}

int k_work_reschedule(struct k_work_delayable *dwork, k_timeout_t delay)
{
	if (delay.ms < 0) {
		return k_work_cancel_delayable(dwork);
	}
	put(&dwork->work, after(delay));
	return 1;
}

int k_work_cancel(struct k_work *work)
{
	if (work->pending) {
		take_out(work);
	}
	return 0;
}

int k_work_cancel_delayable(struct k_work_delayable *dwork)
{
	return k_work_cancel(&dwork->work);
}

bool k_work_is_pending(const struct k_work *work)
{
	return work->pending;
}

bool k_work_delayable_is_pending(const struct k_work_delayable *dwork)
{
	return dwork->work.pending;
}

int64_t k_work_delayable_remaining_ms(const struct k_work_delayable *dwork)
{
	uint64_t now = z_sim_now();

	return dwork->work.pending && dwork->work.due > now ? (int64_t)(dwork->work.due - now) : 0;
}

void z_sim_timer_fire(struct k_work *work)
{
	struct k_timer *t = CONTAINER_OF(work, struct k_timer, work);

	t->status++;
	if (t->period_ms > 0) {
		put(work, z_sim_now() + (uint64_t)t->period_ms);
	}
	if (t->expiry != NULL) {
		t->expiry(t);
	}
}

void k_timer_init(struct k_timer *timer, k_timer_expiry_t expiry, k_timer_stop_t stop)
{
	memset(timer, 0, sizeof(*timer));
	timer->work.handler = z_sim_timer_fire;
	timer->expiry = expiry;
	timer->stop = stop;
}

void k_timer_start(struct k_timer *timer, k_timeout_t duration, k_timeout_t period)
{
	timer->period_ms = period.ms > 0 ? period.ms : 0;
	timer->status = 0;
	if (duration.ms < 0) {
		k_work_cancel(&timer->work);
		return;
	}
	put(&timer->work, after(duration));
}

void k_timer_stop(struct k_timer *timer)
{
	bool ran = timer->work.pending;

	k_work_cancel(&timer->work);
	if (ran && timer->stop != NULL) {
		timer->stop(timer);
	}
}

uint32_t k_timer_status_get(struct k_timer *timer)
{
	uint32_t s = timer->status;

	timer->status = 0;
	return s;
}

int64_t k_timer_remaining_ms(const struct k_timer *timer)
{
	uint64_t now = z_sim_now();

	return timer->work.pending && timer->work.due > now ? (int64_t)(timer->work.due - now) : 0;
}

int64_t k_uptime_get(void)
{
	return (int64_t)(z_sim_now() - z_sim_boot_ms);
}

static struct k_work *earliest(uint64_t by)
{
	struct k_work *best = NULL;

	for (struct k_work *w = pending; w != NULL; w = w->next) {
		if (w->due <= by && (best == NULL || w->due < best->due ||
				     (w->due == best->due && w->seq < best->seq))) {
			best = w;
		}
	}
	return best;
}

void z_sim_work_run(uint64_t now_ms)
{
	struct k_work *w;
	unsigned int n = 0;

	asked = UINT64_MAX; /* this wake-up came */
	while ((w = earliest(now_ms)) != NULL) {
		if (++n > SAME_TIME_MAX) {
			z_sim_log(LOG_LEVEL_ERR, "kernel",
				  "work items queue themselves again at once: the clock would stop; "
				  "the rest 1 ms later");
			want(now_ms + 1U);
			return;
		}
		take_out(w);
		w->handler(w);
	}
	if ((w = earliest(UINT64_MAX)) != NULL) {
		want(w->due);
	}
}

void z_sim_work_drop(void)
{
	while (pending != NULL) {
		take_out(pending);
	}
}
