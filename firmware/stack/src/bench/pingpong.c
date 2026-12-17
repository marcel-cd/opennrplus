// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * pingpong — see pingpong.h for the idea, doc/node/pingpong.org for usage.
 * This file: shared state, tybus (state table and actions), start / stop.
 * The other pieces are listed in pingpong_priv.h.
 *
 * Two threads touch this module:
 *  - tybus (lowest priority): start / stop / done, from the state table;
 *  - the PHY backend's event thread (cooperative): every radio event,
 *    and scheduling the next operation right after it (pingpong_run.c).
 * `pp_lock` serialises them. `pp_session` is bumped on every start and
 * stop and sits in each operation handle, so late events of an old run
 * are ignored.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <onrp/phy.h>
#include <tybus/tybus.h>

#include "bench.h"
#include "bench_evt.h"
#include "pingpong.h"
#include "pingpong_priv.h"

LOG_MODULE_REGISTER(pingpong, CONFIG_ONRP_NODE_LOG_LEVEL);

/* ---- State ------------------------------------------------------------------ */

struct onrp_phy *pp_phy;
K_MUTEX_DEFINE(pp_lock);
struct pingpong_stats pp_stats;
uint8_t pp_session;
uint32_t pp_count_limit;
atomic_t pp_role = ATOMIC_INIT(PINGPONG_IDLE);

static uint32_t start_count;

/* ---- tybus ----------------------------------------------------------------- */

TB_EVENT_NAME(PINGPONG, START_PING);
TB_EVENT_NAME(PINGPONG, START_PONG);
TB_EVENT_NAME(PINGPONG, START_FT);
TB_EVENT_NAME(PINGPONG, START_PT);
TB_EVENT_NAME(PINGPONG, STOP);
TB_EVENT_NAME(PINGPONG, DONE);

TB_STATE_NAME(PINGPONG, DOWN);
TB_STATE_NAME(PINGPONG, IDLE);
TB_STATE_NAME(PINGPONG, PING);
TB_STATE_NAME(PINGPONG, PONG);
TB_STATE_NAME(PINGPONG, FT);
TB_STATE_NAME(PINGPONG, PT);

static void act_start_ping(const TyBusEvent *e);
static void act_start_pong(const TyBusEvent *e);
static void act_start_ft(const TyBusEvent *e);
static void act_start_pt(const TyBusEvent *e);
static void act_stop(const TyBusEvent *e);
static void act_done(const TyBusEvent *e);

static const TyBusStateTableRow table[] = {
	/* state, event, cond, entry, next, exit, stop */
	{PINGPONG_STATE_DOWN, BENCH_EVENT_PHY_UP, NULL, NULL, PINGPONG_STATE_IDLE, NULL, true},
	{PINGPONG_STATE_IDLE, BENCH_EVENT_PHY_DOWN, NULL, NULL, PINGPONG_STATE_DOWN, NULL, true},
	/* The radio command refuses while running; stop anyway if it comes. */
	{PINGPONG_STATE_PING, BENCH_EVENT_PHY_DOWN, NULL, act_stop, PINGPONG_STATE_DOWN, NULL,
	 true},
	{PINGPONG_STATE_PONG, BENCH_EVENT_PHY_DOWN, NULL, act_stop, PINGPONG_STATE_DOWN, NULL,
	 true},
	{PINGPONG_STATE_FT, BENCH_EVENT_PHY_DOWN, NULL, act_stop, PINGPONG_STATE_DOWN, NULL, true},
	{PINGPONG_STATE_PT, BENCH_EVENT_PHY_DOWN, NULL, act_stop, PINGPONG_STATE_DOWN, NULL, true},
	{PINGPONG_STATE_IDLE, PINGPONG_EVENT_START_PING, NULL, act_start_ping,
	 PINGPONG_STATE_PING, NULL, true},
	{PINGPONG_STATE_IDLE, PINGPONG_EVENT_START_PONG, NULL, act_start_pong,
	 PINGPONG_STATE_PONG, NULL, true},
	{PINGPONG_STATE_IDLE, PINGPONG_EVENT_START_FT, NULL, act_start_ft, PINGPONG_STATE_FT,
	 NULL, true},
	{PINGPONG_STATE_IDLE, PINGPONG_EVENT_START_PT, NULL, act_start_pt, PINGPONG_STATE_PT,
	 NULL, true},
	{PINGPONG_STATE_PING, PINGPONG_EVENT_STOP, NULL, act_stop, PINGPONG_STATE_IDLE, NULL,
	 true},
	{PINGPONG_STATE_PONG, PINGPONG_EVENT_STOP, NULL, act_stop, PINGPONG_STATE_IDLE, NULL,
	 true},
	{PINGPONG_STATE_FT, PINGPONG_EVENT_STOP, NULL, act_stop, PINGPONG_STATE_IDLE, NULL, true},
	{PINGPONG_STATE_PT, PINGPONG_EVENT_STOP, NULL, act_stop, PINGPONG_STATE_IDLE, NULL, true},
	{PINGPONG_STATE_PING, PINGPONG_EVENT_DONE, NULL, act_done, PINGPONG_STATE_IDLE, NULL,
	 true},
	{PINGPONG_STATE_PONG, PINGPONG_EVENT_DONE, NULL, act_done, PINGPONG_STATE_IDLE, NULL,
	 true},
	{PINGPONG_STATE_FT, PINGPONG_EVENT_DONE, NULL, act_done, PINGPONG_STATE_IDLE, NULL, true},
	{PINGPONG_STATE_PT, PINGPONG_EVENT_DONE, NULL, act_done, PINGPONG_STATE_IDLE, NULL, true},
};

static TyBusSubscriber sub =
	TB_SUBSCRIBER("pingpong", table, TB_ROW_COUNT(table), PINGPONG_STATE_DOWN);

/* lock held; the run is over (count reached / fatal). */
void pp_finish(void)
{
	atomic_set(&pp_role, PINGPONG_IDLE);
	pp_session++;
	tyBusPublish(PINGPONG_EVENT_DONE, NULL, 0);
}

/* ---- tybus actions (tybus thread) ------------------------------------------------ */

/* lock held */
static void run_begin(enum pingpong_role r)
{
	pp_session++;
	pp_stats.role = r;
	pp_stats_clear();
	pp_count_limit = start_count;
	atomic_set(&pp_role, r);
}

/* lock held; the start failed before anything was scheduled. */
static void run_abort(const char *what, int err)
{
	LOG_ERR("%s: start failed (%d)", what, err);
	pp_finish();
}

/* One start action per role: begin the run, let the role schedule. */
static void run_start(enum pingpong_role r, const char *what, int (*role_start)(void))
{
	k_mutex_lock(&pp_lock, K_FOREVER);
	run_begin(r);

	int err = role_start();

	if (err) {
		run_abort(what, err);
	}
	k_mutex_unlock(&pp_lock);
}

static void act_start_ping(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	run_start(PINGPONG_PING, "ping", pp_ping_start);
}

static void act_start_pong(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	run_start(PINGPONG_PONG, "pong", pp_pong_start);
}

static void act_start_ft(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	run_start(PINGPONG_FT, "ft", pp_ft_start);
}

static void act_start_pt(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	run_start(PINGPONG_PT, "pt", pp_pt_start);
}

static void act_stop(const TyBusEvent *e)
{
	ARG_UNUSED(e);

	k_mutex_lock(&pp_lock, K_FOREVER);
	atomic_set(&pp_role, PINGPONG_IDLE);
	pp_session++;
	(void)onrp_phy_cancel(pp_phy, ONRP_PHY_HANDLE_ALL);
	pp_retry_cancel();
	LOG_INF("stopped");
	pp_log_summary();
	k_mutex_unlock(&pp_lock);
}

static void act_done(const TyBusEvent *e)
{
	ARG_UNUSED(e);

	k_mutex_lock(&pp_lock, K_FOREVER);
	LOG_INF("done");
	pp_log_summary();
	k_mutex_unlock(&pp_lock);
}

/* ---- API --------------------------------------------------------------------------- */

void pingpong_init(struct onrp_phy *phy)
{
	pp_phy = phy;
	pp_stats_clear();
	tyBusSubscribe(&sub);
}

struct onrp_phy *pingpong_phy(void)
{
	return pp_phy;
}

bool pingpong_ready(void)
{
	return tyBusState(&sub) != PINGPONG_STATE_DOWN;
}

enum pingpong_role pingpong_role(void)
{
	return (enum pingpong_role)atomic_get(&pp_role);
}

static int start(enum pingpong_role r, uint32_t count, const char *event)
{
	if (!pingpong_ready()) {
		return -EAGAIN;
	}
	if (pingpong_role() != PINGPONG_IDLE) {
		return -EBUSY;
	}

	/* The role's power profile first: the settings check depends on it. */
	int err = onrp_phy_profile_set(pp_phy, pingpong_profile_for(r));

	if (err) {
		return err;
	}
	if (pingpong_cfg_check(r, NULL) != 0) {
		return -EINVAL;
	}
	start_count = count;
	return tyBusPublish(event, NULL, 0);
}

int pingpong_start_ping(uint32_t count)
{
	return start(PINGPONG_PING, count, PINGPONG_EVENT_START_PING);
}

int pingpong_start_pong(void)
{
	return start(PINGPONG_PONG, 0, PINGPONG_EVENT_START_PONG);
}

int pingpong_start_ft(void)
{
	return start(PINGPONG_FT, 0, PINGPONG_EVENT_START_FT);
}

int pingpong_start_pt(uint32_t count)
{
	return start(PINGPONG_PT, count, PINGPONG_EVENT_START_PT);
}

int pingpong_stop(void)
{
	if (pingpong_role() == PINGPONG_IDLE) {
		return -EALREADY;
	}
	return tyBusPublish(PINGPONG_EVENT_STOP, NULL, 0);
}
