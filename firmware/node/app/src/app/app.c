// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * app.c — composition root.
 *
 * Order matters: every module subscribes to tybus first, then the radio
 * comes up and APP_EVENT_PHY_UP tells them it's usable.
 *
 * Today the ping-pong module owns the PHY event callback. When the MAC
 * exists, the MAC owns it and the apps sit on the OpenNR+ API.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/phy.h>
#include <onrp/phy/nrf91.h>

#include "app.h"
#include "events.h"
#include "pingpong.h"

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

int app_init(void)
{
	struct onrp_phy *phy = app_phy();

	pingpong_init(phy);

	const struct onrp_phy_cfg cfg = {
		.network_id = CONFIG_ONRP_NODE_NETWORK_ID,
		.carrier = CONFIG_ONRP_NODE_CARRIER,
		.profile = BOOT_PROFILE,
	};

	int err = onrp_phy_init(phy, &cfg, pingpong_on_phy_evt, NULL);

	if (err) {
		LOG_ERR("DECT PHY failed to start (%d)", err);
		tyBusPublish(APP_EVENT_PHY_FAILED, NULL, 0);
		return err;
	}

	tyBusPublish(APP_EVENT_PHY_UP, NULL, 0);
	LOG_INF("ready — 'pp ping' on one board, 'pp pong' on the other");
	return 0;
}
