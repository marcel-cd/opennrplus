// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * app.c — composition root.
 *
 * Order matters: every module subscribes to tybus first, then the node
 * (<onrp/node.h>, modules/mac) brings the radio up and APP_EVENT_PHY_UP
 * tells them it's usable.
 *
 * Three modules use the radio, one at a time: the node (`mac …`; it
 * starts at boot with its keys), the ping-pong tool and the guard
 * experiment (`radio gap`). The tools get every radio event through the
 * node's tap and ignore it unless they run; the node's before_start keeps
 * it off while one does.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/phy.h>
#include <onrp/phy/nrf91.h>

#include "about.h"
#include "app.h"
#include "events.h"
#include "join_auto.h"
#include "join_button.h"
#include "led.h"
#include "node_mac.h"
#include "node_mac_store.h"
#include "pingpong.h"
#include "radio_gap.h"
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

struct onrp_phy *app_phy(void)
{
	/* The node runs on the nRF9151's modem. */
	return onrp_phy_nrf91();
}

/* The tools' share of the radio's events (its event thread). */
static void on_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	pingpong_on_phy_evt(phy, evt, user);
	radio_gap_on_phy_evt(evt); /* `radio gap`, bench test 4.2f */
}

int app_init(void)
{
	struct onrp_phy *phy = app_phy();

	int err;

	pingpong_init(phy);
	/* The autostart flag, battery or mains, routing (bench): the node is
	 * set up with them. */
	(void)node_mac_store_init();
	/* The node, and with it the radio: its identity, keys and membership
	 * from flash. */
	err = node_mac_init(on_phy_evt);
	if (err) {
		LOG_ERR("DECT PHY failed to start (%d)", err);
		tyBusPublish(APP_EVENT_PHY_FAILED, NULL, 0);
		return err;
	}
	/* The user's join intent (the button, J2). */
	(void)join_button_init();
	/* Every member reports in; the demo node adds its readings. What
	 * it is (model, firmware) once after each start and join. */
	(void)report_init();
	(void)about_init();
	/* The LED: the join and the link. The demo node (5.3): its readings,
	 * events and what comes from the backend. */
	(void)led_init();
	(void)sensor_app_init();
	/* Idle until something starts: the build's profile (MEAS=idle
	 * measures it); the node sets its own at each start. */
	(void)onrp_phy_profile_set(phy, BOOT_PROFILE);

	tyBusPublish(APP_EVENT_PHY_UP, NULL, 0);
	LOG_INF("ready — 'pp ping' on one board, 'pp pong' on the other; 'mac pt start' for the MAC");
	/* With stored keys the PT starts by itself (node_mac_store.h; not
	 * in the measurement builds). */
	node_mac_store_autostart();
	/* Without a network the node looks for one by itself (join_auto.h,
	 * the join intent of J2; not in the measurement builds). */
	join_auto_init();
	return 0;
}
