// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* sensor_app internals shared by its files (not an API). */

#ifndef SENSOR_PRIV_H_
#define SENSOR_PRIV_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One reading (sensor_read.c); a has_ flag false: not read. */
struct sensor_values {
	bool has_env, has_battery, has_charging;
	int32_t temperature_cc;
	uint32_t humidity_cpct, pressure_pa;
	uint32_t battery_mv;
	bool charging;
};

void sensor_read(struct sensor_values *v);
/* Whether the BME688 and the charger are there (logged at init). */
void sensor_read_init(void);

/* A message from the backend, in the app's thread (sensor_down.c). */
void sensor_downlink(const uint8_t *data, size_t len);

/* The accelerometer's activity (sensor_motion.c): calls sensor_app_motion(). */
void sensor_motion_init(void);
void sensor_app_motion(void);

#endif /* SENSOR_PRIV_H_ */
