// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   time_sync.h
 * @brief  SNTP wall-clock sync, gated on NET_UP.
 *
 * Without a real wall clock the gateway can't:
 *   - verify TLS server certs (mbedtls compares notBefore/notAfter
 *     against `time(NULL)`; 1970 fails every handshake),
 *   - timestamp `gw/status` and `dev/<>/event` payloads correctly,
 *   - check the cloud-issued cert's `validUntil` window.
 *
 * Module behaviour:
 *   - Subscribes to NET_EVENT_UP via tybus.
 *   - On the first NET_UP, calls esp_netif_sntp_init() against
 *     pool.ntp.org. Subsequent NET_UPs are no-ops (SNTP keeps polling
 *     in the background).
 *   - When the daemon completes a sync, publishes TIME_EVENT_SYNCED
 *     once and flips time_sync_is_synced() to true.
 */
#ifndef TIME_SYNC_TIME_SYNC_H
#define TIME_SYNC_TIME_SYNC_H

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t time_sync_init(void);

/* True once SNTP has set the system clock at least once since boot. */
bool time_sync_is_synced(void);

/* Block for up to @p timeout_ms waiting for the first sync. Returns
 * ESP_OK on sync, ESP_ERR_TIMEOUT otherwise. Safe to call from any
 * task — uses an event group internally. */
esp_err_t time_sync_wait(uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* TIME_SYNC_TIME_SYNC_H */
