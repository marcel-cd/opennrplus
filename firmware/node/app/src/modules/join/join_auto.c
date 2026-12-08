// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_auto — see join_auto.h. A join starts on the system work queue (as
 * the button's); how one ended comes over tybus from the node's joined
 * hook (APP_EVENT_JOINED, APP_EVENT_JOIN_ENDED).
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <onrp/node_join.h>
#include <onrp/phy.h>

#include "app.h"
#include "events.h"
#include "join_auto.h"
#include "node_mac.h"
#include "node_mac_store.h"
#include "pingpong.h"

LOG_MODULE_REGISTER(join_auto, CONFIG_APP_LOG_LEVEL);

#define PAUSE_MAX_S   ((uint32_t)CONFIG_ONRP_NODE_JOIN_AUTO_PAUSE_MAX_S)
#define PAUSE_FIRST_S MIN(30U, PAUSE_MAX_S)

static atomic_t pause_s = ATOMIC_INIT(PAUSE_FIRST_S); /* the next pause */
static atomic_t stopped;                              /* `join stop` */

/* Without a network: neither a member nor keys (bench keys from `mac
 * keys` are a network too). */
static bool no_network(void)
{
	return !node_mac_member() && !node_mac_have_keys();
}

/* The node looks by itself: on in the build and by `mac auto`, not
 * stopped, without a network. */
static bool looking(void)
{
	return PAUSE_MAX_S > 0U && node_mac_store_auto() && !atomic_get(&stopped) &&
	       no_network();
}

/* The radio is on and nothing runs on it: neither a tool (ping-pong) nor
 * the MAC (a sink, a pledge started by hand). A join would stop it. */
static bool radio_free(void)
{
	return onrp_phy_power(app_phy()) == ONRP_PHY_POWER_ON &&
	       pingpong_role() == PINGPONG_IDLE && !node_mac_running();
}

static void try_join(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(next, try_join);

/* The next join after the pause, the pause after it twice as long (up to
 * the setting); the pause in s. */
static uint32_t plan(void)
{
	uint32_t s = (uint32_t)atomic_get(&pause_s);

	(void)k_work_reschedule(&next, K_SECONDS(s));
	atomic_set(&pause_s, (atomic_val_t)MIN(2U * s, PAUSE_MAX_S));
	return s;
}

/* A join now; one that cannot start is tried again after the pause. */
static int start(void)
{
	int err = onrp_node_join(node_mac_node());

	if (err != 0 && err != -EALREADY && looking()) {
		LOG_INF("no join now (%d): looking again in %u s", err, plan());
	}
	return err;
}

static void try_join(struct k_work *w)
{
	ARG_UNUSED(w);
	if (!looking()) {
		return;
	}
	if (!radio_free()) {
		LOG_INF("no network, the radio in use: looking again in %u s", plan());
		return;
	}
	LOG_INF("no network: looking for one that is open for joining");
	(void)start();
}

/* A join ended without a network: another after the pause. A network
 * that refused it or did not answer was excluded (the operator may
 * approve it later, J2 Remote); none that announces joining was heard. */
static void on_ended(const TyBusEvent *e)
{
	struct onrp_node_join_info i;

	ARG_UNUSED(e);
	if (!looking()) {
		return;
	}
	onrp_node_join_info(node_mac_node(), &i);
	LOG_INF("%s: looking again in %u s",
		i.excluded > 0U ? "refused or no answer" : "none open", plan());
}

static void on_joined(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&pause_s, PAUSE_FIRST_S);
	(void)k_work_cancel_delayable(&next);
}

static const TyBusStateTableRow table[] = {
	/* state, event, cond, entry, next, exit, stop */
	{NULL, APP_EVENT_JOIN_ENDED, NULL, on_ended, NULL, NULL, false},
	{NULL, APP_EVENT_JOINED, NULL, on_joined, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("join_auto", table, TB_ROW_COUNT(table), NULL);

void join_auto_init(void)
{
	tyBusSubscribe(&sub);
	if (!no_network()) {
		return; /* a member's or the bench keys' PT: the MAC's autostart */
	}
	if (!looking()) {
		LOG_INF("no network: the button or 'join start' joins one (%s)",
			PAUSE_MAX_S == 0U ? "looking by itself off" : "autostart off");
		return;
	}
	(void)k_work_reschedule(&next, K_NO_WAIT);
}

int join_auto_now(void)
{
	atomic_set(&stopped, 0);
	atomic_set(&pause_s, PAUSE_FIRST_S);
	(void)k_work_cancel_delayable(&next);
	return start();
}

void join_auto_stop(void)
{
	atomic_set(&stopped, 1);
	(void)k_work_cancel_delayable(&next);
	onrp_node_join_stop(node_mac_node());
}

void join_auto_left(void)
{
	if (looking()) {
		atomic_set(&pause_s, PAUSE_FIRST_S);
		LOG_INF("no network: looking for one in %u s", plan());
	}
}

int32_t join_auto_next_s(void)
{
	if (!k_work_delayable_is_pending(&next)) {
		return -1;
	}
	return (int32_t)(k_ticks_to_ms_ceil64(k_work_delayable_remaining_get(&next)) / 1000U);
}
