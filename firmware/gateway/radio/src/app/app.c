// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * app.c — composition root of the gateway radio.
 *
 * The host link comes up first, so the host sees the radio (and can
 * reset it) even while the modem is still starting or failed to start.
 * Then the node (mac/gw_mac.c, <onrp/node.h>) brings the radio up as the
 * network's sink — an FT in the immediate power profile; it starts once
 * the host gave the network (`!F`) and its MAC configuration (`!C`).
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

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
	/* The radio is the DK's nRF9151 modem. */
	err = gw_mac_init();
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
