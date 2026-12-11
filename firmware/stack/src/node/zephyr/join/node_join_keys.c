// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The key change on a member (rule K2, three phases; plan 4.5d-3b): a pair
 * from the join server is held — opened with, not sealed with, since the
 * node's router may not hold it yet — until the switch; then it seals and
 * the old pair stays only to open with for the grace (rekey.grace_s of the
 * node's settings): nodes that missed the switch still seal with it. Then
 * it is dropped; "join/old" names it, so a reset in the grace drops it at
 * once (a removed node knows the old pair). On the join thread.
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "node_join_priv.h"
#include <onrp/node_net.h>

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

static int64_t due_ms; /* the old pair's drop, 0: none */

/* The Key Index of the pair that does not seal, JOIN_NO_INDEX none. */
static uint8_t other_pair(struct onrp_node *n)
{
	struct onrp_node_key_info k;

	for (unsigned int i = 0; i < 2U; i++) {
		if (onrp_node_keys_info(n, i, &k) == 0 && !k.seals) {
			return k.index;
		}
	}
	return JOIN_NO_INDEX;
}

static void drop(struct onrp_node *n, uint8_t index)
{
	int err = onrp_node_keys_drop(n, index);

	due_ms = 0;
	(void)join_old_save(JOIN_NO_INDEX);
	if (err == 0 || err == -ENOENT) {
		LOG_INF("MAC keys under Key Index %u dropped (the grace is over)", index);
	} else {
		LOG_WRN("MAC keys under Key Index %u not dropped (%d)", index, err);
	}
}

int join_keys_take(struct onrp_node *n, const struct onrp_cojp_update *u)
{
	uint8_t old;
	int err = 0;

	if (u->has_keys) {
		/* Over the pair that does not seal: one held from before, or the
		 * old one of the last switch, whose grace then ends now. */
		err = onrp_node_keys_set(n, u->key_index, u->mac_cipher_key, u->mac_integrity_key);
		if (err == 0 && join_old_get() != JOIN_NO_INDEX && other_pair(n) == u->key_index) {
			due_ms = 0;
			(void)join_old_save(JOIN_NO_INDEX);
		}
		LOG_INF("MAC keys under Key Index %u held%s", u->key_index,
			u->seal ? "" : ", sealing with the old ones until the switch");
	}
	if (err == 0 && u->seal) {
		err = onrp_node_keys_use(n, u->key_index);
		old = other_pair(n);
		if (err == 0 && old != JOIN_NO_INDEX) {
			uint32_t grace_s = n->settings.rekey.grace_s;

			due_ms = k_uptime_get() + (int64_t)grace_s * 1000;
			(void)join_old_save(old);
			LOG_INF("sealing with Key Index %u; Key Index %u opened %u s more",
				u->key_index, old, grace_s);
		}
	}
	return err;
}

void join_keys_init(struct onrp_node *n)
{
	uint8_t old = join_old_get();

	if (old != JOIN_NO_INDEX) {
		drop(n, old); /* switched before the reset: its grace is unknown */
	}
}

int32_t join_keys_wait_ms(void)
{
	int64_t d = due_ms - k_uptime_get();

	return due_ms == 0 ? -1 : d > 0 ? (int32_t)MIN(d, INT32_MAX) : 0;
}

void join_keys_timer(struct onrp_node *n)
{
	uint8_t old = join_old_get();

	if (due_ms != 0 && k_uptime_get() >= due_ms && old != JOIN_NO_INDEX) {
		drop(n, old);
	}
}
