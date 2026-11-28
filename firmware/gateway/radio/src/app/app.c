// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * app.c — composition root of the gateway radio.
 *
 * The host link comes up first, so the host sees the radio (and can
 * reset it) even while the modem is still starting or failed to start.
 * Then the PHY comes up as a mains-powered FT: the immediate power
 * profile, the one with the shortest reaction time (doc/architecture.md,
 * PHY port).
 *
 * No MAC yet (plan task 4.2): the PHY event callback only counts.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/phy.h>
#include <onrp/phy/nrf91.h>

#include "app.h"
#include "events.h"
#include "link.h"

LOG_MODULE_DECLARE(app, CONFIG_APP_LOG_LEVEL);

static atomic_t phy_events;

static void on_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	ARG_UNUSED(phy);
	ARG_UNUSED(evt);
	ARG_UNUSED(user);
	atomic_inc(&phy_events);
}

int app_init(void)
{
	int err = link_init();

	if (err) {
		LOG_ERR("host link failed to start (%d)", err);
	}

	const struct onrp_phy_cfg cfg = {
		.network_id = CONFIG_ONRP_GW_NETWORK_ID,
		.carrier = CONFIG_ONRP_GW_CARRIER,
		.profile = ONRP_PHY_PROFILE_IMMEDIATE,
	};

	/* The radio is the DK's nRF9151 modem. */
	err = onrp_phy_init(onrp_phy_nrf91(), &cfg, on_phy_evt, NULL);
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
