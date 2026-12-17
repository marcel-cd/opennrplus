// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's join, by itself (<onrp/node_join.h>): a device without a
 * network that was started joins one, and after a join that ended without
 * a network tries again after a pause, each a random quarter longer (no
 * two devices in step). A device that must save power (power_constrained)
 * pauses 30 s, then twice as long each time, up to
 * CONFIG_ONRP_NODE_JOIN_PAUSE_MAX_S: a try keeps its receiver on. Any
 * other pauses 5 s only, so it is in within a pass of its search after
 * someone opened joining. The node's start and stop come here
 * first (the service's start and stop, <onrp/node_env.h>). A try runs on
 * the system work queue.
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include <onrp/node_id.h>
#include <onrp/node_join.h>
#include <onrp/node_net.h>

#include "node_join_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#define PAUSE_FIRST_S 30U
#define PAUSE_MAINS_S 5U /* a device that need not save power */
#define PAUSE_MAX_S   ((uint32_t)CONFIG_ONRP_NODE_JOIN_PAUSE_MAX_S)

static struct onrp_node *node;
static atomic_t looking; /* started without a network: joins until it has one */
static atomic_t halted;  /* stopped by the app: a join's end leaves it stopped */
static atomic_t pause_s = ATOMIC_INIT(PAUSE_FIRST_S); /* the next pause */

/* Neither a member nor keys given by hand (a bench network's). */
static bool no_network(void)
{
	struct join_membership m;
	struct onrp_node_key_info k;

	return !join_store_get(&m) && onrp_node_keys_info(node, 0, &k) != 0;
}

static void try(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(next, try);

/* The next try after the pause, the pause after it twice as long; the
 * pause in s. */
static uint32_t plan(void)
{
	bool save = node->cfg.power_constrained;
	uint32_t s = save ? (uint32_t)atomic_get(&pause_s) : PAUSE_MAINS_S;
	uint8_t eui[ONRP_NODE_EUI64_LEN];
	uint32_t more_ms;

	onrp_node_id_eui64(eui); /* each device its own */
	more_ms = (k_cycle_get_32() ^ sys_get_le32(&eui[4])) % (s * 250U);

	(void)k_work_reschedule(&next, K_MSEC(s * 1000U + more_ms));
	if (save) {
		atomic_set(&pause_s, (atomic_val_t)MIN(2U * s, PAUSE_MAX_S));
	}
	return s;
}

/* A join now; one that cannot start (the before_join hook refused) is
 * tried again after the pause. */
static void begin(void)
{
	int err = node_join_begin(node);

	if (err != 0 && err != -EALREADY) {
		LOG_INF("no join now (%d): again in %u s", err, plan());
	}
}

static void try(struct k_work *w)
{
	ARG_UNUSED(w);
	if (!atomic_get(&looking)) {
		return;
	}
	if (!no_network()) {
		atomic_set(&looking, 0);
		return;
	}
	LOG_INF("no network: looking for one that lets devices in");
	begin();
}

void node_join_auto_init(struct onrp_node *n)
{
	node = n;
}

int node_join_auto_start(void *ctx)
{
	ARG_UNUSED(ctx);
	atomic_set(&halted, 0);
	if (node->cfg.role != ONRP_NODE_ROLE_NODE || !no_network()) {
		atomic_set(&looking, 0);
		return 0; /* a node of its network: it starts as it is */
	}
	if (!atomic_cas(&looking, 0, 1)) {
		return -EALREADY;
	}
	atomic_set(&pause_s, PAUSE_FIRST_S);
	LOG_INF("no network: looking for one that lets devices in");
	begin();
	return 1;
}

bool node_join_auto_stop(void *ctx)
{
	bool was = atomic_set(&looking, 0) != 0;
	bool run = join_run_running();

	ARG_UNUSED(ctx);
	atomic_set(&halted, 1);
	(void)k_work_cancel_delayable(&next);
	if (run) {
		node_join_end();
	}
	return was || run;
}

void node_join_auto_asked(void)
{
	atomic_set(&halted, 0);
	atomic_set(&pause_s, PAUSE_FIRST_S);
	(void)k_work_cancel_delayable(&next);
}

void node_join_auto_off(void)
{
	atomic_set(&looking, 0);
	(void)k_work_cancel_delayable(&next);
}

void node_join_auto_ended(int result)
{
	if (result == 0) {
		atomic_set(&looking, 0);
		atomic_set(&pause_s, PAUSE_FIRST_S);
		(void)k_work_cancel_delayable(&next);
	} else if (atomic_get(&looking)) {
		LOG_INF("no network joined (%d): looking again in %u s", result, plan());
	}
}

bool node_join_auto_halted(void)
{
	return atomic_get(&halted) != 0;
}

uint32_t node_join_auto_next_s(void)
{
	if (!k_work_delayable_is_pending(&next)) {
		return 0U;
	}
	return (uint32_t)(k_ticks_to_ms_ceil64(k_work_delayable_remaining_get(&next)) / 1000U) + 1U;
}
