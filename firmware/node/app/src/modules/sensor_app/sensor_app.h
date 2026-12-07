// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The demo node's application (plan 01 5.3, doc/node/sensor-app.org):
 * while joined, an OnrpSensorReport every report interval (the Join
 * Response's, C1) — BME688 (no gas yet) and nPM1300 charger; an OnrpNodeEvent for the
 * button and for motion (ADXL367, at most one per interval), each through
 * the events' outbox (outbox.h: kept until the backend confirmed it); the
 * operator's OnrpLedSet to the LED; the operator's DiagCommand to the
 * diagnostics (plan 01 6.2, node_diag.h). Its own thread; only with
 * CONFIG_ONRP_NODE_SENSOR_APP, stubs otherwise.
 */

#ifndef SENSOR_APP_H_
#define SENSOR_APP_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(CONFIG_ONRP_NODE_SENSOR_APP)

int sensor_app_init(void);
/* Application data from the backend (node_data, the MAC's context): an
 * onrp.mesh.Envelope, queued for the app's thread. */
void sensor_app_on_data(const uint8_t *data, size_t len);
/* The battery from the last report: false if none was read. */
bool sensor_app_battery(uint32_t *mv, bool *charging);
/* The node's sent hook (its thread): for the events' outbox. */
void sensor_app_on_sent(int handle, bool delivered);

#else

static inline void sensor_app_on_sent(int handle, bool delivered)
{
	(void)handle;
	(void)delivered;
}

static inline int sensor_app_init(void)
{
	return 0;
}

static inline void sensor_app_on_data(const uint8_t *data, size_t len)
{
	(void)data;
	(void)len;
}

static inline bool sensor_app_battery(uint32_t *mv, bool *charging)
{
	*mv = 0;
	*charging = false;
	return false;
}

#endif

#endif /* SENSOR_APP_H_ */
