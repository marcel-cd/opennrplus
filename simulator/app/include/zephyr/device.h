// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Zephyr's <zephyr/device.h> for an app in the simulator: a device is its
 * devicetree name, always ready. */

#ifndef SIM_ZEPHYR_DEVICE_H_
#define SIM_ZEPHYR_DEVICE_H_

#include <stdbool.h>

#include <zephyr/devicetree.h>

struct device {
	const char *name;
};

#define DEVICE_DT_GET(node_id)          (&(const struct device){.name = (node_id)})
#define DEVICE_DT_GET_OR_NULL(node_id)  DEVICE_DT_GET(node_id)

static inline bool device_is_ready(const struct device *dev)
{
	return dev != 0;
}

#endif /* SIM_ZEPHYR_DEVICE_H_ */
