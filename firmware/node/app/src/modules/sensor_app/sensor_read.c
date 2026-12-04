// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The Thingy:91 X's sensors on the nRF9151's I2C (plan 01 5.3): the
 * BME688 (Zephyr's bme680 driver: temperature, humidity, pressure) and
 * the nPM1300 charger
 * (battery voltage, charging). One forced measurement per report: the
 * BME688 sleeps between.
 *
 * No gas resistance: the driver enables the BME680's gas measurement
 * (CTRL_GAS_1 run_gas, bit 4); the BME688 has it in bit 5 and reads at
 * other registers, so its gas value never changes. It waits for a BME688
 * driver (doc/node/sensor-app.org).
 */

#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/sensor/npm13xx_charger.h>
#include <zephyr/logging/log.h>

#include "sensor_priv.h"

LOG_MODULE_DECLARE(sensor_app, CONFIG_APP_LOG_LEVEL);

/* nPM1300 BCHGCHARGESTATUS: trickle, constant current, constant voltage. */
#define CHG_CHARGING_MASK 0x1CU

static const struct device *const env = DEVICE_DT_GET_ANY(bosch_bme680);
static const struct device *const chg = DEVICE_DT_GET_ANY(nordic_npm1300_charger);

static bool ready(const struct device *d)
{
	return d != NULL && device_is_ready(d);
}

void sensor_read_init(void)
{
	LOG_INF("BME688 %s, charger %s", ready(env) ? "ready" : "missing",
		ready(chg) ? "ready" : "missing");
}

static void read_env(struct sensor_values *v)
{
	struct sensor_value t, h, p;

	if (!ready(env) || sensor_sample_fetch(env) != 0 ||
	    sensor_channel_get(env, SENSOR_CHAN_AMBIENT_TEMP, &t) != 0 ||
	    sensor_channel_get(env, SENSOR_CHAN_HUMIDITY, &h) != 0 ||
	    sensor_channel_get(env, SENSOR_CHAN_PRESS, &p) != 0) {
		return;
	}
	v->has_env = true;
	v->temperature_cc = t.val1 * 100 + t.val2 / 10000;
	v->humidity_cpct = (uint32_t)(h.val1 * 100 + h.val2 / 10000);
	v->pressure_pa = (uint32_t)(p.val1 * 1000 + p.val2 / 1000); /* kPa */
}

static void read_charger(struct sensor_values *v)
{
	struct sensor_value u, st;

	if (!ready(chg) || sensor_sample_fetch(chg) != 0) {
		return;
	}
	if (sensor_channel_get(chg, SENSOR_CHAN_GAUGE_VOLTAGE, &u) == 0 && u.val1 >= 0) {
		v->has_battery = true;
		v->battery_mv = (uint32_t)(u.val1 * 1000 + u.val2 / 1000);
	}
	if (sensor_channel_get(chg, (enum sensor_channel)SENSOR_CHAN_NPM13XX_CHARGER_STATUS,
			       &st) == 0) {
		v->has_charging = true;
		v->charging = ((uint32_t)st.val1 & CHG_CHARGING_MASK) != 0U;
	}
}

void sensor_read(struct sensor_values *v)
{
	*v = (struct sensor_values){0};
	read_env(v);
	read_charger(v);
}
