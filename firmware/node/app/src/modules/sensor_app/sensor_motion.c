// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Motion (plan 01 5.3): the ADXL367's referenced activity detection
 * (its threshold and time from the driver's Kconfig, inactivity off),
 * its INT1 interrupt on the global work thread. The app turns it into
 * an event, at most one per report interval.
 */

#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>

#include "sensor_priv.h"

LOG_MODULE_DECLARE(sensor_app, CONFIG_APP_LOG_LEVEL);

static const struct device *const accel = DEVICE_DT_GET_ANY(adi_adxl367);

static void on_activity(const struct device *dev, const struct sensor_trigger *trig)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(trig);
	sensor_app_motion();
}

void sensor_motion_init(void)
{
	static const struct sensor_trigger trig = {
		.type = SENSOR_TRIG_THRESHOLD,
		.chan = SENSOR_CHAN_ACCEL_XYZ,
	};
	int err = accel != NULL && device_is_ready(accel) ? 0 : -ENODEV;

	if (err == 0) {
		err = sensor_trigger_set(accel, &trig, on_activity);
	}
	LOG_INF("motion %s (%d)", err == 0 ? "armed" : "not available", err);
}
