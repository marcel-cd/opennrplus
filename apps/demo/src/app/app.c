// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * app.c — composition root.
 *
 * Order matters: every module subscribes to tybus first, then the node
 * (<onrp/node.h>, modules/mac) brings the radio up and starts.
 *
 * The radio's test tools (`pp`, `radio`) are the stack's
 * (CONFIG_ONRP_BENCH_RADIO, a build with BENCH=1): they use the radio
 * while the node is stopped (`mac stop`).
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/phy.h>
#include <onrp/phy/nrf91.h>

#include "app.h"
#include "join_button.h"
#include "led.h"
#include "node_mac.h"
#include "report.h"
#include "sensor_app.h"

LOG_MODULE_DECLARE(app, CONFIG_APP_LOG_LEVEL);

#if defined(CONFIG_ONRP_NODE_PROFILE_STANDBY_LBT)
#define BOOT_PROFILE ONRP_PHY_PROFILE_STANDBY_LBT
#elif defined(CONFIG_ONRP_NODE_PROFILE_STANDBY_NO_LBT)
#define BOOT_PROFILE ONRP_PHY_PROFILE_STANDBY_NO_LBT
#else
#define BOOT_PROFILE ONRP_PHY_PROFILE_IMMEDIATE
#endif

int app_init(void)
{
	int err;

	/* The node, and with it the radio: its identity, keys and membership
	 * from flash. */
	err = node_mac_init();
	if (err) {
		LOG_ERR("DECT PHY failed to start (%d)", err);
		return err;
	}
	/* The user's join intent (the button, J2). */
	(void)join_button_init();
	/* Every member reports in; the demo node adds its readings. (What
	 * it is and its diagnostics: the stack, CONFIG_ONRP_NODE_DIAG.) */
	(void)report_init();
	/* The LED: the join and the link. The demo node: its readings, events
	 * and what comes from the backend (doc/node/sensor-app.org). */
	(void)led_init();
	(void)sensor_app_init();
	/* Idle until something starts: the build's profile (MEAS=idle
	 * measures it); the node sets its own at each start. */
	(void)onrp_phy_profile_set(onrp_phy_nrf91(), BOOT_PROFILE);

	if (IS_ENABLED(CONFIG_ONRP_BENCH_RADIO)) {
		LOG_INF("ready — 'pp ping' on one board, 'pp pong' on the other ('mac stop' first)");
	}
	/* The node starts: a member of its network, or with keys given by
	 * hand; a board without a network joins one by itself (the stack,
	 * J2). Not in the measurement builds: they never start the MAC. */
	if (IS_ENABLED(CONFIG_ONRP_NODE_MAC_STORE)) {
		(void)node_mac_start();
	}
	return 0;
}
