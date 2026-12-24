// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's way back in (rule K2): a member whose keys missed a
 * key change hears its network, but its parents drop its secured
 * Association Requests (a Key Index they no longer hold) and answer none.
 * After JOIN_BACK_AFTER parents in a row that answered none (the node's
 * unanswered hook, <onrp/node_env.h>) it joins again with its own key
 * pair (K1): a pledge at any parent of its own network, also while joining
 * is closed (J1 for a member, pt_select.c, ft_assoc.c); the join server
 * admits a node it knows without approval and gives it the network's keys
 * now. A join that brings no keys leaves the node as it was; the next one
 * waits 1 min, then twice as long each time, a random quarter more (no two
 * nodes in step): up to 1 h when the join server itself refused it (its
 * sealed answer), only up to 10 min when nobody took it or answered — any
 * sender can be a parent that does not (impl.). Associated again, the
 * waits start anew.
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include <onrp/node_id.h>

#include "node_join_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#define JOIN_BACK_AFTER   2U    /* parents in a row that answered none */
#define JOIN_BACK_FIRST_S 60U   /* the wait after a join back that failed */
#define JOIN_BACK_MAX_S   3600U /* its longest: the join server refused it, */
#define JOIN_BACK_QUIET_S 600U  /* ... no answer */

static struct onrp_node *node;
static atomic_t wait_s = ATOMIC_INIT(JOIN_BACK_FIRST_S); /* after the next failed one */
static atomic_t not_before_s; /* uptime in s before which none starts */
static atomic_t joining;      /* the join running is one back */

void node_join_back_init(struct onrp_node *n)
{
	node = n;
}

void node_join_back_unanswered(void *ctx, unsigned int times)
{
	struct join_membership m;
	int err;

	ARG_UNUSED(ctx);
	if (times < JOIN_BACK_AFTER || node_join_auto_halted() || join_run_running() ||
	    !join_store_get(&m)) {
		return; /* a bench network's keys given by hand: no join server knows it */
	}
	if (k_uptime_seconds() < (int64_t)atomic_get(&not_before_s)) {
		return;
	}
	LOG_WRN("%u parents of its network answered none of its requests: its keys may have "
		"missed a key change, joining again", times);
	atomic_set(&joining, 1);
	err = node_join_begin(node);
	if (err != 0 && err != -EALREADY) {
		node_join_back_ended(err);
	}
}

void node_join_back_linked(void)
{
	atomic_set(&wait_s, JOIN_BACK_FIRST_S);
	atomic_set(&not_before_s, 0);
}

bool node_join_back_ended(int result)
{
	uint32_t max = join_run_refused() ? JOIN_BACK_MAX_S : JOIN_BACK_QUIET_S;
	uint32_t s = MIN((uint32_t)atomic_get(&wait_s), max);
	uint8_t eui[ONRP_NODE_EUI64_LEN];
	uint32_t more;

	onrp_node_id_eui64(eui); /* each device its own */
	more = (k_cycle_get_32() ^ sys_get_le32(&eui[4])) % (s / 4U + 1U);
	if (!atomic_cas(&joining, 1, 0)) {
		return false;
	}
	if (result == 0) {
		node_join_back_linked();
		return true;
	}
	atomic_set(&not_before_s, (atomic_val_t)(k_uptime_seconds() + s + more));
	atomic_set(&wait_s, (atomic_val_t)MIN(2U * s, max));
	LOG_WRN("no way back in (%d): the next try not before %u s, after parents that do "
		"not answer", result, s + more);
	return true;
}
