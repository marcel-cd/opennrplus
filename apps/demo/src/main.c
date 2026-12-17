// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * main.c — banner + composition root. Everything else (tybus wiring,
 * module init, radio bring-up) lives in app/app.c. Keep this file boring.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <modem/nrf_modem_lib.h>

#include "app.h"
#include "board_sleep.h"

LOG_MODULE_REGISTER(app, CONFIG_APP_LOG_LEVEL);

int main(void)
{
	board_sleep();

	if (IS_ENABLED(CONFIG_ONRP_NODE_FLOOR)) {
		/* Floor build. A modem never started after reset does not sit
		 * in its lowest state: start the modem library once and shut
		 * it down cleanly (Nordic's verified recipe for the nRF91
		 * floor). Then nothing runs; the CPU sleeps in idle. */
		(void)nrf_modem_lib_init();
		(void)nrf_modem_lib_shutdown();
		return 0;
	}

	LOG_INF("=== OpenNR+ demo — board %s ===", CONFIG_BOARD);
	return app_init();
}
