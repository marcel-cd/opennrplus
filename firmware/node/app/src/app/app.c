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

#include "app.h"
#include "events.h"
#include "pingpong.h"

LOG_MODULE_DECLARE(app, CONFIG_APP_LOG_LEVEL);

#if defined(CONFIG_ONRP_NODE_RADIO_MODE_LOW_LATENCY_STANDBY)
#define BOOT_RADIO_MODE ONRP_PHY_MODE_LOW_LATENCY_STANDBY
#elif defined(CONFIG_ONRP_NODE_RADIO_MODE_NON_LBT_STANDBY)
#define BOOT_RADIO_MODE ONRP_PHY_MODE_NON_LBT_STANDBY
#else
#define BOOT_RADIO_MODE ONRP_PHY_MODE_LOW_LATENCY
#endif

int app_init(void)
{
	pingpong_init();

	const struct onrp_phy_cfg cfg = {
		.network_id = CONFIG_ONRP_NODE_NETWORK_ID,
		.carrier = CONFIG_ONRP_NODE_CARRIER,
		.radio_mode = BOOT_RADIO_MODE,
	};

	int err = onrp_phy_init(&cfg, pingpong_on_phy_evt);

	if (err) {
		LOG_ERR("DECT PHY failed to start (%d)", err);
		tyBusPublish(APP_EVENT_PHY_FAILED, NULL, 0);
		return err;
	}

	tyBusPublish(APP_EVENT_PHY_UP, NULL, 0);
	LOG_INF("ready — 'pp ping' on one board, 'pp pong' on the other");
	return 0;
}
