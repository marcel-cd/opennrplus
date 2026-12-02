// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * app.c — composition root.
 *
 * Order matters: every module subscribes to tybus first, then the radio
 * comes up and APP_EVENT_PHY_UP tells them it's usable.
 *
 * Three modules use the radio, one at a time: the ping-pong tool, the
 * MAC (bench tests, `mac …`; the PT starts at boot when keys are
 * stored) and the guard experiment (`radio gap`). Each gets every PHY
 * event and ignores it unless it runs. Later the MAC owns the radio and
 * the apps sit on the OpenNR+ API.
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

/* The PHY event callback (the backend's event thread). */
static void on_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	pingpong_on_phy_evt(phy, evt, user);
	node_mac_on_phy_evt(phy, evt, user);
	radio_gap_on_phy_evt(evt); /* `radio gap`, bench test 4.2f */
}

int app_init(void)
{
	struct onrp_phy *phy = app_phy();

	pingpong_init(phy);
	/* The identity first: the MAC's temporary Long RD ID comes from it. */
	(void)identity_init();
	if (node_mac_init(phy) != 0) {
		LOG_ERR("MAC init failed");
	} else {
		/* The stored MAC keys and autostart flag (bench). */
		(void)node_mac_store_init();
		/* The network joined (5.2): its Long RD ID to the MAC. */
		(void)join_client_init();
		/* The demo node (5.3): the LED, reports and events. */
		(void)led_init();
		(void)sensor_app_init();
	}

	const struct onrp_phy_cfg cfg = {
		/* the joined network's (5.2), else the build's */
		.network_id = join_client_network_id(CONFIG_ONRP_NODE_NETWORK_ID),
		.carrier = CONFIG_ONRP_NODE_CARRIER,
		.profile = BOOT_PROFILE,
	};

	int err = onrp_phy_init(phy, &cfg, on_phy_evt, NULL);

	if (err) {
		LOG_ERR("DECT PHY failed to start (%d)", err);
		tyBusPublish(APP_EVENT_PHY_FAILED, NULL, 0);
		return err;
	}

	tyBusPublish(APP_EVENT_PHY_UP, NULL, 0);
	LOG_INF("ready — 'pp ping' on one board, 'pp pong' on the other; 'mac pt start' for the MAC");
	/* With stored keys the PT starts by itself (node_mac_store.h; not
	 * in the measurement builds). */
	node_mac_store_autostart();
	return 0;
}
