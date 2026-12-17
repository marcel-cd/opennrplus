// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Zephyr's <zephyr/kernel.h> for an app in the simulator: work items,
 * timers and the uptime on the simulator's clock (src/app_kernel.c). One
 * thread: a work item runs to its end, then the next; a mutex never
 * waits. Nothing that blocks — k_sleep() does not build here: a work
 * item scheduled for later does the same, on the node too.
 */

#ifndef SIM_ZEPHYR_KERNEL_H_
#define SIM_ZEPHYR_KERNEL_H_

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

/* A time span in ms; K_FOREVER -1. */
typedef struct {
	int64_t ms;
} k_timeout_t;

#define K_MSEC(t)    ((k_timeout_t){(int64_t)(t)})
#define K_USEC(t)    K_MSEC(((int64_t)(t) + 999) / 1000)
#define K_SECONDS(t) K_MSEC((int64_t)(t) * 1000)
#define K_MINUTES(t) K_SECONDS((int64_t)(t) * 60)
#define K_HOURS(t)   K_MINUTES((int64_t)(t) * 60)
#define K_NO_WAIT    K_MSEC(0)
#define K_FOREVER    ((k_timeout_t){-1})
#define K_TIMEOUT_EQ(a, b) ((a).ms == (b).ms)

/* ---- Work items ----------------------------------------------------------- */

struct k_work;
typedef void (*k_work_handler_t)(struct k_work *work);

struct k_work {
	k_work_handler_t handler;
	struct k_work *next; /* the pending ones (the simulator's) */
	uint64_t due;        /* ms */
	uint64_t seq;
	bool pending;
};

struct k_work_delayable {
	struct k_work work;
};

#define K_WORK_DEFINE(name, h)           struct k_work name = {.handler = (h)}
#define K_WORK_DELAYABLE_DEFINE(name, h) struct k_work_delayable name = {.work = {.handler = (h)}}

void k_work_init(struct k_work *work, k_work_handler_t handler);
void k_work_init_delayable(struct k_work_delayable *dwork, k_work_handler_t handler);
/* Run it as soon as the work before it ran: 1 queued, 0 queued already. */
int k_work_submit(struct k_work *work);
/* Run it after delay: 1 scheduled, 0 pending already (unchanged). */
int k_work_schedule(struct k_work_delayable *dwork, k_timeout_t delay);
/* ... the same, also when pending: its time moves. */
int k_work_reschedule(struct k_work_delayable *dwork, k_timeout_t delay);
int k_work_cancel(struct k_work *work);
int k_work_cancel_delayable(struct k_work_delayable *dwork);
bool k_work_is_pending(const struct k_work *work);
bool k_work_delayable_is_pending(const struct k_work_delayable *dwork);
/* The ms until it runs, 0 not pending. */
int64_t k_work_delayable_remaining_ms(const struct k_work_delayable *dwork);

static inline struct k_work_delayable *k_work_delayable_from_work(struct k_work *work)
{
	return CONTAINER_OF(work, struct k_work_delayable, work);
}

/* ---- Timers ----------------------------------------------------------------- */

struct k_timer;
typedef void (*k_timer_expiry_t)(struct k_timer *timer);
typedef void (*k_timer_stop_t)(struct k_timer *timer);

/* Its expiry function runs as a work item (on Zephyr: in an interrupt). */
struct k_timer {
	struct k_work work;
	k_timer_expiry_t expiry;
	k_timer_stop_t stop;
	int64_t period_ms;
	uint32_t status;
	void *user_data;
};

void z_sim_timer_fire(struct k_work *work);
#define K_TIMER_DEFINE(name, exp, stp)                                                      \
	struct k_timer name = {.work = {.handler = z_sim_timer_fire}, .expiry = (exp), .stop = (stp)}

void k_timer_init(struct k_timer *timer, k_timer_expiry_t expiry, k_timer_stop_t stop);
void k_timer_start(struct k_timer *timer, k_timeout_t duration, k_timeout_t period);
void k_timer_stop(struct k_timer *timer);
uint32_t k_timer_status_get(struct k_timer *timer);
int64_t k_timer_remaining_ms(const struct k_timer *timer);

static inline void k_timer_user_data_set(struct k_timer *timer, void *user_data)
{
	timer->user_data = user_data;
}

static inline void *k_timer_user_data_get(const struct k_timer *timer)
{
	return timer->user_data;
}

/* ---- Time ------------------------------------------------------------------- */

/* Since the node was switched on, ms. */
int64_t k_uptime_get(void);

static inline uint32_t k_uptime_get_32(void)
{
	return (uint32_t)k_uptime_get();
}

static inline uint32_t k_uptime_seconds(void)
{
	return (uint32_t)(k_uptime_get() / 1000);
}

static inline int64_t k_uptime_delta(int64_t *reftime)
{
	int64_t now = k_uptime_get(), delta = now - *reftime;

	*reftime = now;
	return delta;
}

/* Nothing waits in the simulator: a busy wait passes no time. */
static inline void k_busy_wait(uint32_t usec)
{
	(void)usec;
}

#define Z_SIM_BLOCKS                                                                        \
	__attribute__((error("blocks: not in the simulator — schedule a work item for later "   \
			     "(k_work_schedule), on the node too")))
Z_SIM_BLOCKS int32_t k_sleep(k_timeout_t timeout);
Z_SIM_BLOCKS int32_t k_msleep(int32_t ms);
Z_SIM_BLOCKS int32_t k_usleep(int32_t us);

/* ---- Mutexes: one thread, never contended -------------------------------- */

struct k_mutex {
	int locked;
};

#define K_MUTEX_DEFINE(name) struct k_mutex name = {0}

static inline int k_mutex_init(struct k_mutex *m)
{
	m->locked = 0;
	return 0;
}

static inline int k_mutex_lock(struct k_mutex *m, k_timeout_t timeout)
{
	(void)timeout;
	m->locked++;
	return 0;
}

static inline int k_mutex_unlock(struct k_mutex *m)
{
	return m->locked > 0 ? (m->locked--, 0) : -EINVAL;
}

#endif /* SIM_ZEPHYR_KERNEL_H_ */
