// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * main.c — banner + composition root. Everything else lives in
 * app/app.c. Keep this file boring.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <app_version.h>

#include "app.h"

LOG_MODULE_REGISTER(app, CONFIG_APP_LOG_LEVEL);

int main(void)
{
	LOG_INF("=== OpenNR+ gateway radio %s — board %s ===",
		APP_VERSION_STRING, CONFIG_BOARD);
	return app_init();
}
