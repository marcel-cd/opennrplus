// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_event.c — see gw_event.h.
 *
 * Mirror of boot_event.c's UplinkEnvelope wrap; the shared bits are
 * factored here so OTA modules and any future GW-event source build
 * the same proto-encoded frame without copy-pasting 25 lines each.
 */

#include "gw_event.h"

#include <string.h>
#include <time.h>

#include "esp_log.h"

#include "pb_encode.h"
#include "cloud-uplink_001.pb.h"

#include "cloud/identity.h"
#include "config/config.h"
#include "config/config_keys.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "gw_event";

static void
resolve_gateway_code(char *out, size_t out_sz)
{
    if (identity_is_enrolled() &&
        identity_get_serial(out, out_sz) == ESP_OK &&
        out[0] != '\0') {
        return;
    }
    (void)config_get_str(CFG_GW_CODE, out, out_sz, NULL);
}

esp_err_t
gw_event_publish(onrp_cloud_GatewayEvent_Type type,
                 const void *payload, size_t payload_len)
{
    onrp_cloud_UplinkEnvelope env = onrp_cloud_UplinkEnvelope_init_zero;

    time_t now = 0;
    time(&now);
    env.has_ts = true;
    env.ts.seconds = (int64_t)now;
    env.ts.nanos   = 0;

    resolve_gateway_code(env.gateway_code, sizeof(env.gateway_code));

    env.which_payload = onrp_cloud_UplinkEnvelope_gateway_event_tag;
    onrp_cloud_GatewayEvent *ev = &env.payload.gateway_event;
    ev->type = type;

    if (payload_len > sizeof(ev->payload.bytes)) {
        ESP_LOGW(TAG, "payload %u > %u — dropping",
                 (unsigned)payload_len,
                 (unsigned)sizeof(ev->payload.bytes));
        return ESP_ERR_INVALID_SIZE;
    }
    if (payload_len > 0 && payload != NULL) {
        memcpy(ev->payload.bytes, payload, payload_len);
        ev->payload.size = (pb_size_t)payload_len;
    } else {
        ev->payload.size = 0;
    }

    uint8_t buf[768];
    pb_ostream_t stream = pb_ostream_from_buffer(buf, sizeof(buf));
    if (!pb_encode(&stream, onrp_cloud_UplinkEnvelope_fields, &env)) {
        ESP_LOGW(TAG, "UplinkEnvelope encode failed: %s",
                 PB_GET_ERROR(&stream));
        return ESP_FAIL;
    }

    int id = mqtt_publish_tb_proto("gw/event", buf, stream.bytes_written);
    if (id < 0) {
        ESP_LOGW(TAG, "gw/event publish failed (type=%d, %u B)",
                 (int)type, (unsigned)stream.bytes_written);
        return ESP_FAIL;
    }
    return ESP_OK;
}
