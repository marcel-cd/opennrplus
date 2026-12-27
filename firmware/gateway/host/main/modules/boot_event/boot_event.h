// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   boot_event.h
 * @brief  Publish a `boot` GatewayEventUplink on the first BROKER_CONNECTED.
 *
 * Wire format (gateway-event channel — distinct from device events):
 *
 *   {
 *     "ts":      "2026-04-26T10:00:00Z",
 *     "type":    "boot",
 *     "payload": { "firmware": "0.1.0-dev", "reason": "poweron",
 *                  "reset": "poweron" }
 *   }
 *
 * "reset" is the chip's own cause of the start; after a crash "crash"
 * follows with the note the panic handler left (crash_hook.c), and
 * "crash_of" with the version that crashed when another one runs now.
 *
 * Topic: tb/<serial>/gw/event   (QoS 1)
 *
 * Cloud ingest persists these as `gateway_audit` rows (Overview tab).
 * No `deviceCode` field — the topic prefix carries the gateway identity
 * (cert CN), and the gateway-event ingest path doesn't need a device
 * row to attribute against.
 *
 * One publish per boot — the s_fired latch suppresses repeats on MQTT
 * reconnects. Fires only once both BROKER_CONNECTED and SNTP-synced
 * conditions are met so the `ts` carries a real wall-clock value.
 */
#ifndef MOD_BOOT_EVENT_BOOT_EVENT_H
#define MOD_BOOT_EVENT_BOOT_EVENT_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t boot_event_init(void);

#ifdef __cplusplus
}
#endif

#endif /* MOD_BOOT_EVENT_BOOT_EVENT_H */
