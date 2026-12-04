// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * app.c — composition root of the gateway radio.
 *
 * The host link comes up first, so the host sees the radio (and can
 * reset it) even while the modem is still starting or failed to start.
 * Then the PHY comes up as a mains-powered FT: the immediate power
 * profile, the one with the shortest reaction time (doc/architecture.org,
 * PHY port). The MAC (mac/gw_mac.c) owns the PHY events; it starts as
 * FT once the host's `!F` is complete.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/phy.h>
#include <onrp/phy/nrf91.h>

#include "app.h"
#include "events.h"
#include "gw_mac.h"
#include "link.h"

LOG_MODULE_DECLARE(app, CONFIG_APP_LOG_LEVEL);

int app_init(void)
{
	int err = link_init();

	if (err) {
		LOG_ERR("host link failed to start (%d)", err);
	}
	if (gw_mac_init(onrp_phy_nrf91()) != 0) {
		LOG_ERR("MAC init failed");
	}

	const struct onrp_phy_cfg cfg = {
		.network_id = CONFIG_ONRP_RADIO_NETWORK_ID,
		.carrier = CONFIG_ONRP_RADIO_CARRIER,
		.profile = ONRP_PHY_PROFILE_IMMEDIATE,
	};

	/* The radio is the DK's nRF9151 modem. */
	err = onrp_phy_init(onrp_phy_nrf91(), &cfg, gw_mac_on_phy_evt, NULL);
	if (err) {
		LOG_ERR("DECT PHY failed to start (%d)", err);
		tyBusPublish(APP_EVENT_PHY_FAILED, NULL, 0);
	} else {
		tyBusPublish(APP_EVENT_PHY_UP, NULL, 0);
	}

	/* The modem firmware version is only readable with the modem up;
	 * announce the versions now (spec: !V unsolicited at boot). */
	link_announce_version();

	LOG_INF("ready — PHY %s, waiting for the host", err ? "DOWN" : "up");
	return err;
}
