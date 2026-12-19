// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file mesh_relay.c
 * @brief Uplink `M` frames from the radio to the cloud (see mesh_relay.h).
 *
 * Frame payload after the tag (doc/gateway/host-link.org):
 *
 *   bytes 0..7   the node's EUI-64 (fleet table, else its pseudo EUI-64)
 *   bytes 8..9   CVG endpoint, little-endian (TS 103 636-5 6.2.4.2)
 *   bytes 10..   the payload, as the node's application sent it
 *
 * OpenNR+'s own messages (a mesh Envelope) go to dev/<eui64>/status or
 * /event; the app's own, unread, to dev/<eui64>/app — the cloud passes
 * them on to the app's backend (doc/cloud/app-messages.org).
 *
 * The radio has removed the DLC and CVG headers (routing, sequence
 * numbers, segments) and passes only the endpoints below. All work runs
 * on the slip_rx task and is bounded by one payload (decode, re-pack,
 * mqtt enqueue; all non-blocking).
 */

#include "mesh_relay.h"
#include "mesh_peer.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"

#include "pb_decode.h"
#include "pb_encode.h"
#include "cloud-uplink_001.pb.h"
#include "mesh-messages_001.pb.h"

#include <onrp/cvg/ep.h>

#include "cloud/identity.h"
#include "modules/app_msgs/app_msgs.h"
#include "modules/join_server/join_server.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "mesh_relay";

#define MESH_UP_TAG  'M'
#define M_HDR_SIZE   15u  /* EUI-64, endpoint, hops, delay (link version 14) */
#define M_DELAY_UNKNOWN 0xFFFFFFFFu

/* The hops and the delay of the `M` frame in hand (slip_rx task, one
 * frame at a time): into the frame for the cloud. */
static uint8_t  s_hops;
static uint32_t s_delay_ms = M_DELAY_UNKNOWN;

static atomic_uint_fast32_t s_pkt_count;
static atomic_uint_fast32_t s_up_count;
static atomic_uint_fast32_t s_decode_errors;
static atomic_uint_fast32_t s_publish_errors;

void mesh_relay_counts(uint32_t *up, uint32_t *errors)
{
    *up = (uint32_t)atomic_load(&s_up_count);
    *errors = (uint32_t)(atomic_load(&s_decode_errors) + atomic_load(&s_publish_errors));
}

/* Hex-encode an 8-byte EUI-64 into a 17-char buffer (16 hex chars +
 * NUL). MSB-first byte order, matching the topic axis tb/<gw>/dev/
 * <eui64hex>/... and every other surface that carries an EUI. */
static void
eui64_to_hex(const uint8_t eui64[8], char out[17])
{
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < 8; i++) {
        out[i * 2]     = hex[(eui64[i] >> 4) & 0xF];
        out[i * 2 + 1] = hex[ eui64[i]       & 0xF];
    }
    out[16] = '\0';
}

/* The Envelope's `which_payload` picks the topic axis (status / event);
 * the cloud rejects topic↔payload-axis mismatches. */
static const char *
topic_axis_for_payload(uint32_t which_payload)
{
    switch (which_payload) {
    case onrp_mesh_Envelope_onrp_status_report_tag:
    case onrp_mesh_Envelope_onrp_sensor_report_tag:
    case onrp_mesh_Envelope_onrp_diag_tag:
    case onrp_mesh_Envelope_onrp_node_info_tag:
        return "status";
    case onrp_mesh_Envelope_onrp_node_event_tag:
        return "event";
    default:
        return NULL;
    }
}

/* The node's message from where it lies (the link frame) into the
 * GatewayDeviceFrame: no copy of it in the envelope. */
struct span {
    const uint8_t *ptr;
    size_t         len;
};

static bool
encode_span(pb_ostream_t *stream, const pb_field_t *field, void *const *arg)
{
    const struct span *s = *arg;

    return pb_encode_tag_for_field(stream, field) &&
           pb_encode_string(stream, s->ptr, s->len);
}

/* app: the app's own message (app_message), else a mesh Envelope. */
static void
forward_device_frame(const uint8_t eui64[8],
                     const uint8_t *envelope_bytes, size_t envelope_len,
                     const char    *axis_suffix,
                     time_t         received_at,
                     bool           app)
{
    /* The topic carries the node's EUI-64 (16 hex chars); the proto has
     * no device code. */
    char eui_hex[17];
    eui64_to_hex(eui64, eui_hex);

    onrp_cloud_UplinkEnvelope env = onrp_cloud_UplinkEnvelope_init_zero;

    time_t now = 0;
    time(&now);
    env.has_ts = true;
    env.ts.seconds = (int64_t)now;
    env.ts.nanos   = 0;

    (void)identity_get_code(env.gateway_code, sizeof(env.gateway_code));

    env.which_payload = onrp_cloud_UplinkEnvelope_device_frame_tag;
    onrp_cloud_GatewayDeviceFrame *df = &env.payload.device_frame;

    struct span msg = {.ptr = envelope_bytes, .len = envelope_len};

    if (envelope_len > MESH_MSG_MAX) {
        ESP_LOGW(TAG, "mesh envelope too large (%u > %u) — dropping",
                 (unsigned)envelope_len, (unsigned)MESH_MSG_MAX);
        return;
    }
    pb_callback_t *field = app ? &df->app_message : &df->mesh_envelope;

    field->funcs.encode = encode_span;
    field->arg = &msg;

    df->has_received_at = true;
    df->received_at.seconds = (int64_t)received_at;
    df->received_at.nanos   = 0;
    /* What the radio's `M` frame says of its way through the mesh. */
    df->has_hop_count = s_hops != 0U;
    df->hop_count = s_hops;
    df->has_mesh_delay_ms = s_delay_ms != M_DELAY_UNKNOWN;
    df->mesh_delay_ms = s_delay_ms;

    /* mesh_rssi_dbm / mesh_lqi / upstream_neighbor_eui64 stay unset: the
     * `M` frame does not carry them. */

    /* The slip_rx task only: the message and what stands around it
     * (gateway code, two timestamps, the tags). */
    static uint8_t buf[MESH_MSG_MAX + 96];
    pb_ostream_t stream = pb_ostream_from_buffer(buf, sizeof(buf));
    if (!pb_encode(&stream, onrp_cloud_UplinkEnvelope_fields, &env)) {
        ESP_LOGW(TAG, "UplinkEnvelope encode failed: %s",
                 PB_GET_ERROR(&stream));
        atomic_fetch_add(&s_publish_errors, 1);
        return;
    }

    char suffix[40];
    int s = snprintf(suffix, sizeof(suffix), "dev/%s/%s",
                     eui_hex, axis_suffix);
    if (s < 0 || s >= (int)sizeof(suffix)) {
        ESP_LOGW(TAG, "topic suffix overflow");
        return;
    }

    int id = mqtt_publish_tb_proto_kept(suffix, buf, stream.bytes_written);
    if (id >= 0) {
        ESP_LOGI(TAG, "→ tb/<gw>/%s proto id=%d (%u B, env=%u B)",
                 suffix, id,
                 (unsigned)stream.bytes_written, (unsigned)envelope_len);
    } else {
        ESP_LOGW(TAG, "a node's message could not be kept for the broker: dropped");
    }
}

/* OpenNR+'s own messages: the payload IS the nanopb onrp.mesh.Envelope.
 * Decoded only for `which_payload`; forwarded verbatim. */
static void
on_application(const uint8_t eui64[8], const char *eui_hex,
               const uint8_t *payload, size_t len)
{
    onrp_mesh_Envelope env_view = onrp_mesh_Envelope_init_zero;
    pb_istream_t stream = pb_istream_from_buffer(payload, len);

    if (!pb_decode(&stream, onrp_mesh_Envelope_fields, &env_view)) {
        /* Not OpenNR+'s: no cloud topic for it (an app's own messages
         * come on its endpoint). */
        atomic_fetch_add(&s_decode_errors, 1);
        ESP_LOGI(TAG, "%s OpenNR+ endpoint, %u B: not an Envelope (%s) — dropped, "
                      "head %02x %02x %02x %02x", eui_hex, (unsigned)len,
                 PB_GET_ERROR(&stream), len > 0 ? payload[0] : 0,
                 len > 1 ? payload[1] : 0, len > 2 ? payload[2] : 0,
                 len > 3 ? payload[3] : 0);
        return;
    }
    atomic_fetch_add(&s_up_count, 1);

    const char *axis = topic_axis_for_payload(env_view.which_payload);
    if (!axis) {
        ESP_LOGI(TAG, "%s envelope: req=%u payload_tag=%u (no cloud axis — dropped)",
                 eui_hex, (unsigned)env_view.request_id,
                 (unsigned)env_view.which_payload);
        return;
    }
    time_t now = 0;
    time(&now);
    forward_device_frame(eui64, payload, len, axis, now, false);
}

/* The app's own endpoint: its message, unread, to dev/<eui64>/app — and
 * kept for the setup page (app_msgs.h). */
static void
on_app_message(const uint8_t eui64[8], const uint8_t *payload, size_t len)
{
    time_t now = 0;

    time(&now);
    atomic_fetch_add(&s_up_count, 1);
    app_msgs_note(eui64, payload, len);
    forward_device_frame(eui64, payload, len, "app", now, true);
}

/* Decoded application frame from the SLIP transport (tag 'M'). */
static void
on_mesh_app_frame(const uint8_t *buf, size_t len, void *user)
{
    (void)user;
    atomic_fetch_add(&s_pkt_count, 1);

    if (len < M_HDR_SIZE) {
        ESP_LOGW(TAG, "drop runt M frame: len=%u", (unsigned)len);
        return;
    }
    const uint8_t *eui64   = &buf[0];
    uint16_t       ep      = (uint16_t)buf[8] | ((uint16_t)buf[9] << 8);
    s_hops = buf[10];
    s_delay_ms = (uint32_t)buf[11] | ((uint32_t)buf[12] << 8) | ((uint32_t)buf[13] << 16) |
                 ((uint32_t)buf[14] << 24);
    const uint8_t *payload = &buf[M_HDR_SIZE];
    size_t         plen    = len - M_HDR_SIZE;
    char           eui_hex[17];

    eui64_to_hex(eui64, eui_hex);
    ESP_LOGI(TAG, "M from %s, endpoint 0x%04x, %u B", eui_hex, ep, (unsigned)plen);

    switch (ep) {
    case ONRP_CVG_EP_ENVELOPE:
    case ONRP_CVG_EP_ENVELOPE_Q1: /* the same with QoS 1 (rule Q1, link version 9) */
        /* A member is heard: the join server needs the record of its join
         * to send it changes, and asks the cloud if it has none. */
        join_server_heard(eui64);
        on_application(eui64, eui_hex, payload, plen);
        break;
    case ONRP_CVG_EP_APP:
    case ONRP_CVG_EP_APP_Q1: /* link version 13 */
        join_server_heard(eui64);
        on_app_message(eui64, payload, plen);
        break;
    case ONRP_CVG_EP_COJP:
        /* A pledge: the join server here (J3), not the cloud. */
        join_server_handle_uplink(eui64, payload, plen);
        break;
    case ONRP_CVG_EP_COJP_RELAY:
        /* A pledge two hops away or more, through its router. */
        join_server_handle_relay(eui64, payload, plen);
        break;
    case ONRP_CVG_EP_UPDATE_REPORT:
        mesh_update_report(eui_hex, payload, plen);
        break;
    case ONRP_CVG_EP_COJP_MGMT:
        /* Not served: management goes with the join server's OSCORE
         * context (C1). */
        ESP_LOGW(TAG, "%s: CoJP endpoint 0x%04x not served — dropped", eui_hex, ep);
        break;
    default:
        ESP_LOGW(TAG, "%s: endpoint 0x%04x unknown — dropped", eui_hex, ep);
        break;
    }
}

esp_err_t
mesh_relay_init(void)
{
    esp_err_t err = slip_bridge_register_app_handler(
        MESH_UP_TAG, on_mesh_app_frame, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "register app handler '%c' failed: %s",
                 MESH_UP_TAG, esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "listening for SLIP app-frame tag '%c'", MESH_UP_TAG);
    mesh_down_init();
    mesh_peer_init();
    return ESP_OK;
}
