// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_event.h
 * @brief  Centralised publisher for `tb/<gw>/gw/event` —
 *         UplinkEnvelope.gateway_event variant.
 *
 * Every gateway-self event (boot, OTA progress, error) is published
 * to the same MQTT topic with the same proto-envelope shape; this
 * helper hides the UplinkEnvelope build + encode + content-type +
 * publish boilerplate from the call sites.
 *
 * Cloud-side `MqttIngressService` routes on `GatewayEvent.type`; the
 * `payload` field is opaque bytes (today the legacy JSON-shaped body
 * carried verbatim, future structured per-type schemas are fine).
 */

#ifndef CLOUD_GW_EVENT_H
#define CLOUD_GW_EVENT_H

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "cloud-uplink_001.pb.h"  /* onrp_cloud_GatewayEvent_Type */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Publish a GatewayEvent on `tb/<gw>/gw/event`.
 *
 * Builds an UplinkEnvelope with the current wall clock + gateway code,
 * sets `which_payload = gateway_event`, copies @p payload into the
 * event's opaque-bytes field, encodes, and publishes via
 * `mqtt_publish_tb_proto` (content-type=application/x-protobuf).
 *
 * @param type         GatewayEvent.Type enum value (TYPE_BOOT,
 *                     TYPE_OTA_PROGRESS, TYPE_ERROR).
 * @param payload      Opaque event-specific bytes. May be NULL when
 *                     @p payload_len == 0.
 * @param payload_len  Length in bytes; capped at the proto field's
 *                     compile-time max — oversized payloads return
 *                     ESP_ERR_INVALID_SIZE.
 * @return ESP_OK on success; logs + returns an esp_err_t on encode
 *         or publish failure.
 */
esp_err_t gw_event_publish(onrp_cloud_GatewayEvent_Type type,
                           const void *payload, size_t payload_len);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_GW_EVENT_H */
