// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The demo node's application (plan 01 5.3, doc/node/sensor-app.org):
 * its readings in every report (report.h: an OnrpSensorReport every
 * report interval while joined) — BME688 (no gas yet), nPM1300 charger
 * and the outbox's counts; an OnrpNodeEvent for the button and for
 * motion (ADXL367, at most one per interval), each through the events'
 * outbox (outbox.h: kept until the backend confirmed it); the operator's
 * OnrpLedSet to the LED; the operator's DiagCommand to the diagnostics
 * (plan 01 6.2, node_diag.h). Its own thread; only with
 * CONFIG_ONRP_NODE_SENSOR_APP, stubs otherwise.
 */

#ifndef SENSOR_APP_H_
#define SENSOR_APP_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(CONFIG_ONRP_NODE_SENSOR_APP)

int sensor_app_init(void);
/* The backend's OnrpEventAck (downlink.c): queued for the app's thread,
 * where the outbox lives. */
void sensor_app_event_ack(uint32_t epoch, uint32_t seq);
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

static inline void sensor_app_event_ack(uint32_t epoch, uint32_t seq)
{
	(void)epoch;
	(void)seq;
}

static inline bool sensor_app_battery(uint32_t *mv, bool *charging)
{
	*mv = 0;
	*charging = false;
	return false;
}

#endif

#endif /* SENSOR_APP_H_ */
