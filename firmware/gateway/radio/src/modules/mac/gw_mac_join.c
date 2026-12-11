// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Joining open or closed at the FT (plan 4.9, rule J1): the host's join
 * server sends `!J` with the seconds left of its window
 * (doc/gateway/host-link.org). The end is kept here in uptime, so a
 * restart of the FT (a new `!F`) opens it again for the time left; the
 * MAC closes it by itself at the end (onrp_mac_join_open()), also when
 * the host goes silent.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/mac/core.h>
#include <onrp/sink.h>

#include "gw_mac.h"
#include "link.h"

LOG_MODULE_DECLARE(gw_mac, CONFIG_APP_LOG_LEVEL);

static struct k_spinlock lock;
static int64_t end_ms; /* 0 closed, INT64_MAX until closed */

static uint32_t left_s(void)
{
	k_spinlock_key_t key = k_spin_lock(&lock);
	int64_t end = end_ms;
	int64_t now = k_uptime_get();

	k_spin_unlock(&lock, key);
	if (end == 0) {
		return 0;
	}
	if (end == INT64_MAX) {
		return ONRP_MAC_JOIN_UNTIL_CLOSED;
	}
	return end > now ? (uint32_t)((end - now + 999) / 1000) : 0U;
}

void gw_mac_join_apply(void)
{
	int err = onrp_sink_join_open(gw_mac_node(), left_s()); /* kept across a restart */

	if (err) {
		LOG_WRN("joining not applied (%d)", err);
	}
}

/* `!J` (link work queue). */
static void on_join(uint32_t seconds)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	end_ms = seconds == 0U			     ? 0
		 : seconds == LINK_JOIN_UNTIL_CLOSED ? INT64_MAX
						     : k_uptime_get() + (int64_t)seconds * 1000;
	k_spin_unlock(&lock, key);
	gw_mac_join_apply();
}

void gw_mac_join_init(void)
{
	link_join_handler_set(on_join);
}
