// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_status.h
 * @brief  Periodic GatewayStatusUplink publisher.
 *
 * Subscribes: MQTT_EVENT_CONNECTED, MQTT_EVENT_DISCONNECTED,
 *             GW_EVENT_MESH_UPDATE (data = mesh_snapshot_t*)
 *
 * Internal tick timer publishes to tb/{gw}/gw/status when CONNECTED,
 * formatted per cloud/packages/shared/src/mqtt/payloads.ts.
 */
#ifndef MOD_GW_STATUS_H
#define MOD_GW_STATUS_H

#include "esp_err.h"

esp_err_t gw_status_init(void);

#endif /* MOD_GW_STATUS_H */
