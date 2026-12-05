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

#include "app.h"
#include "events.h"
#include "identity.h"
#include "join_client.h"
#include "led.h"
#include "node_mac.h"
#include "node_mac_store.h"
#include "pingpong.h"
#include "radio_gap.h"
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
	/* The identity first: the node's temporary Long RD ID comes from it. */
	(void)identity_init();
	/* The node, and with it the radio (its keys from flash). */
	err = node_mac_init(on_phy_evt);
	if (err) {
		LOG_ERR("DECT PHY failed to start (%d)", err);
		tyBusPublish(APP_EVENT_PHY_FAILED, NULL, 0);
		return err;
	}
	/* The autostart flag and battery or mains (bench). */
	(void)node_mac_store_init();
	/* The network joined (5.2): its IDs to the node. */
	(void)join_client_init();
	/* The demo node (5.3): the LED, reports and events. */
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
	return 0;
}
