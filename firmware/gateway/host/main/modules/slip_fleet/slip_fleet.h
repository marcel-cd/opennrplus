// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   slip_fleet.h
 * @brief  Host-side SLIP 'F' tag — fleet table of the radio.
 *
 * Keeps the radio's fleet table (Long RD ID ↔ EUI-64) in step with
 * device_roster:
 *   - full dump as FLEET_HW_MODEL frames when the radio may have
 *     restarted (SYNC_REQUEST, `?F`, its first answer);
 *   - per entry on every roster push: HW_MODEL for added / changed
 *     entries, REMOVE for dropped ones.
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SLIP_FLEET_EUI64_LEN 8

/* Register the 'F' SLIP handler. Call once during app_init AFTER
 * slip_bridge_init + device_roster_init. */
esp_err_t slip_fleet_init(void);

/* Push a single (eui64, hw_model, long_rd_id) binding to the radio. */
esp_err_t slip_fleet_send_hw_model(const uint8_t eui64[SLIP_FLEET_EUI64_LEN],
                                   uint8_t hw_model, uint32_t long_rd_id);

/* Tell the radio an eui64 left the roster. */
esp_err_t slip_fleet_send_remove(const uint8_t eui64[SLIP_FLEET_EUI64_LEN]);

/* Queue a full roster dump to the radio (runs on slip_fleet's task). */
esp_err_t slip_fleet_dump_roster(void);

#ifdef __cplusplus
}
#endif
