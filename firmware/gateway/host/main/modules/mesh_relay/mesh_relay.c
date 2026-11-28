// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file mesh_relay.c
 * @brief Forward EFR-relayed mesh frames to the cloud as protobuf
 *        UplinkEnvelopes (cloud-uplink_001).
 *
 * The EFR ships each leaf-originated mesh payload to us as a SLIP
 * application frame tagged 'M', payload:
 *
 *   bytes 0..7  : sender EUI-64
 *   bytes 8..   : mesh_frame (the leaf's app-side wrapper)
 *
 * The mesh's IPv6 prefix lives entirely on the EFR; nothing crosses
 * the SLIP transport as a routable packet (see slip_bridge.c). We
 * register an app-frame handler on the SLIP module and run all
 * processing on the slip_rx task — the work is bounded by one mesh
 * envelope (decode + verbatim re-pack + mqtt enqueue, all
 * non-blocking).
 *
 * The mesh_frame's TinyFrame payload IS the nanopb-encoded
 * `onrp.mesh.Envelope`. We decode just enough (`which_payload`) to
 * pick the cloud's topic axis — the verbatim envelope bytes are
 * forwarded into `GatewayDeviceFrame.mesh_envelope` so the device's
 * event tag (onrp_mac) stays intact end-to-end.
 */

#include "mesh_relay.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"

#include "pb_decode.h"
#include "pb_encode.h"
#include "cloud-uplink_001.pb.h"
#include "mesh-messages_001.pb.h"

#include "framing/tinyframe.h"
#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "config/config.h"
#include "modules/cojp_relay/cojp_relay.h"
#include "modules/device_roster/device_roster.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "mesh_relay";

/* Wire-format tag identifying a mesh-forwarded application frame.
 * Must match efr-br/src/modules/mesh/mesh_forward.c. */
#define MESH_FORWARD_TAG 'M'

/* mesh_frame wire format (8-byte header), reproduced here so we can
 * decode without pulling in the leaf's full mesh_frame module.
 *
 *   offset  size  field
 *     0      1    version (= MESH_FRAME_VERSION)
 *     1      1    type    (16 = TINYFRAME → payload is a TF frame)
 *     2      1    group   (0 for unicast)
 *     3      1    flags   (qos + ack bits — we don't act on these)
 *     4      2    seq     (LE)
 *     6      2    payload_len (LE)
 *     8     ...   payload
 */
#define MESH_FRAME_HDR_SIZE       8
#define MESH_FRAME_VERSION        0x01u
#define MESH_FRAME_TYPE_TINYFRAME 16u

/* Sender EUI-64 prefix added by mesh_forward.c. */
#define FWD_HDR_SIZE              8

static atomic_uint_fast32_t s_pkt_count;
static atomic_uint_fast32_t s_envelope_count;
static atomic_uint_fast32_t s_decode_errors;
static atomic_uint_fast32_t s_publish_errors;

/* Shared between the SLIP app-frame handler and the TF callback.
 * Synchronous call chain on a single task — no locking needed. */
static struct {
    const uint8_t *eui64;
    time_t         received_at;
} s_current;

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

/* Mirror of gw_status.c — gateway_code from identity post-enrol,
 * CFG_GW_CODE pre-enrol. */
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

/* Inspect the inner mesh Envelope's `which_payload` to pick the topic
 * axis (status / event). Cloud rejects topic↔payload-axis mismatches.
 *
 * The OnrpProvisioning* Envelope tags that used to route to the
 * `provisioning` axis were removed from mesh-messages_001.proto when
 * the CoJP+OSCORE migration landed — provisioning traffic is now
 * opaque OSCORE bytes carried in TinyFrame type 0x43/0x44, dispatched
 * by `cojp_relay` (RFC 9031 CoJP over OSCORE). */
static const char *
topic_axis_for_payload(uint32_t which_payload)
{
    switch (which_payload) {
    case onrp_mesh_Envelope_onrp_status_report_tag:
        return "status";
    case onrp_mesh_Envelope_onrp_flow_event_tag:
    case onrp_mesh_Envelope_onrp_ota_result_tag:
        return "event";
    default:
        return NULL;
    }
}

static void
forward_device_frame(const uint8_t eui64[8],
                     const uint8_t *envelope_bytes, size_t envelope_len,
                     const char    *axis_suffix,
                     time_t         received_at)
{
    /* Topic axis is the leaf's EUI-64 in hex (16 chars), matching the
     * cloud-side migration off deviceCode. The proto's deviceCode
     * field is gone; cloud reads the EUI from the topic. */
    char eui_hex[17];
    eui64_to_hex(eui64, eui_hex);

    onrp_cloud_UplinkEnvelope env = onrp_cloud_UplinkEnvelope_init_zero;

    time_t now = 0;
    time(&now);
    env.has_ts = true;
    env.ts.seconds = (int64_t)now;
    env.ts.nanos   = 0;

    resolve_gateway_code(env.gateway_code, sizeof(env.gateway_code));

    env.which_payload = onrp_cloud_UplinkEnvelope_device_frame_tag;
    onrp_cloud_GatewayDeviceFrame *df = &env.payload.device_frame;

    if (envelope_len > sizeof(df->mesh_envelope.bytes)) {
        ESP_LOGW(TAG, "mesh envelope too large (%u > %u) — dropping",
                 (unsigned)envelope_len,
                 (unsigned)sizeof(df->mesh_envelope.bytes));
        return;
    }
    memcpy(df->mesh_envelope.bytes, envelope_bytes, envelope_len);
    df->mesh_envelope.size = (pb_size_t)envelope_len;

    df->has_received_at = true;
    df->received_at.seconds = (int64_t)received_at;
    df->received_at.nanos   = 0;

    /* mesh_rssi_dbm / mesh_lqi / hop_count / upstream_neighbor_eui64
     * left unset until mesh_forward.c on the EFR side ships packetbuf
     * attributes alongside each forwarded frame. */

    static uint8_t buf[768];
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

    int id = mqtt_publish_tb_proto(suffix, buf, stream.bytes_written);
    if (id >= 0) {
        ESP_LOGI(TAG, "→ tb/<gw>/%s proto id=%d (%u B, env=%u B)",
                 suffix, id,
                 (unsigned)stream.bytes_written, (unsigned)envelope_len);
    } else {
        ESP_LOGD(TAG, "publish skipped (broker offline)");
    }
}

static void
on_tf_frame(uint8_t type, uint16_t id,
            const uint8_t *payload, size_t payload_len, void *user)
{
    (void)id;
    (void)user;

    /* TinyFrame type byte is the dispatch discriminator on the
     * mesh→cloud uplink path. 0x10 is the long-standing proto
     * Envelope path; 0x43 / 0x44 / 0x45 are CoJP (RFC 9031):
     *   0x43 = direct from pledge (gateway-as-JP, single-hop) —
     *          link-layer source EUI is the pledge.
     *   0x44 = JP-Stateless-Encapsulation from a joined-leaf JP-N
     *          (multi-hop) — link-layer source EUI is the JP-N,
     *          pledge EUI is the first 8 bytes of the TF payload.
     *   0x45 = management response from a bonded node
     *          (proto/docs/cojp-mgmt.md).
     * The EUI here is the IPv6 source's IID (tsch_api udp_rx_cb), i.e.
     * the originating node even across RPL hops, not the last hop.
     * Anything else is a leaf-side bug — log and drop. */
    if (type == TF_TYPE_OSCORE) {
        cojp_relay_handle_uplink(
            s_current.eui64 ? s_current.eui64 : (const uint8_t[8]){0},
            payload, payload_len);
        return;
    }
    if (type == TF_TYPE_JP_RELAY) {
        cojp_relay_handle_jp_relay_uplink(
            s_current.eui64 ? s_current.eui64 : (const uint8_t[8]){0},
            payload, payload_len);
        return;
    }
    if (type == TF_TYPE_COJP_MGMT) {
        cojp_relay_handle_mgmt_uplink(
            s_current.eui64 ? s_current.eui64 : (const uint8_t[8]){0},
            payload, payload_len);
        return;
    }

    if (type != TF_TYPE_PROTO_ENVELOPE) {
        ESP_LOGW(TAG, "drop TF: unexpected type=0x%02x payload_len=%u",
                 type, (unsigned)payload_len);
        return;
    }

    /* Routing decode. The struct fields are NOT used downstream —
     * cloud receives the verbatim TF payload as `mesh_envelope`. We
     * only consult `which_payload` to pick status vs event. */
    onrp_mesh_Envelope env_view = onrp_mesh_Envelope_init_zero;
    pb_istream_t stream = pb_istream_from_buffer(payload, payload_len);
    if (!pb_decode(&stream, onrp_mesh_Envelope_fields, &env_view)) {
        atomic_fetch_add(&s_decode_errors, 1);
        ESP_LOGW(TAG, "mesh Envelope decode failed: %s",
                 PB_GET_ERROR(&stream));
        return;
    }
    atomic_fetch_add(&s_envelope_count, 1);

    const char *axis = topic_axis_for_payload(env_view.which_payload);
    if (!axis) {
        ESP_LOGI(TAG,
                 "envelope: req=%u  payload_tag=%u (no cloud axis — dropping)",
                 (unsigned)env_view.request_id,
                 (unsigned)env_view.which_payload);
        return;
    }

    ESP_LOGD(TAG, "leaf frame: payload_tag=%u",
             (unsigned)env_view.which_payload);

    forward_device_frame(s_current.eui64 ? s_current.eui64
                                         : (const uint8_t[8]){0},
                         payload, payload_len,
                         axis, s_current.received_at);
}

/* Decoded application frame from the SLIP transport (tag 'M').
 * Layout matches mesh_forward.c's wire:
 *   bytes  0..7  : sender EUI-64
 *   bytes  8..   : mesh_frame */
static void
on_mesh_app_frame(const uint8_t *buf, size_t len, void *user)
{
    (void)user;
    atomic_fetch_add(&s_pkt_count, 1);

    if (len < FWD_HDR_SIZE + MESH_FRAME_HDR_SIZE) {
        ESP_LOGW(TAG, "drop runt frame: len=%u", (unsigned)len);
        return;
    }
    const uint8_t *eui64 = &buf[0];
    const uint8_t *mf    = &buf[FWD_HDR_SIZE];
    size_t         mflen = len - FWD_HDR_SIZE;

    if (mf[0] != MESH_FRAME_VERSION) {
        ESP_LOGW(TAG, "drop: mesh_frame version=0x%02x (expect 0x%02x)",
                 mf[0], MESH_FRAME_VERSION);
        return;
    }
    uint8_t  type           = mf[1];
    uint16_t mf_payload_len = (uint16_t)mf[6] | ((uint16_t)mf[7] << 8);
    if (mf_payload_len + MESH_FRAME_HDR_SIZE > mflen) {
        ESP_LOGW(TAG, "drop: mesh_frame payload_len=%u > available=%u",
                 (unsigned)mf_payload_len,
                 (unsigned)(mflen - MESH_FRAME_HDR_SIZE));
        return;
    }

    if (type != MESH_FRAME_TYPE_TINYFRAME) {
        ESP_LOGI(TAG,
                 "rx mesh_frame: eui=%02x%02x…  type=%u  payload_len=%u (unhandled)",
                 eui64[0], eui64[1], type, (unsigned)mf_payload_len);
        return;
    }

    time_t now = 0;
    time(&now);
    s_current.eui64       = eui64;
    s_current.received_at = now;

    /* Fresh decoder per frame: each forwarded packet is exactly one
     * TinyFrame, so we don't carry state across calls. */
    static uint8_t  tf_buf[TF_MAX_PAYLOAD];
    tf_decoder_t    dec;
    tf_decoder_init(&dec, tf_buf, sizeof(tf_buf), on_tf_frame, NULL);
    tf_decoder_feed(&dec, &mf[MESH_FRAME_HDR_SIZE], mf_payload_len);

    s_current.eui64 = NULL;
}

esp_err_t
mesh_relay_init(void)
{
    esp_err_t err = slip_bridge_register_app_handler(
        MESH_FORWARD_TAG, on_mesh_app_frame, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "register app handler '%c' failed: %s",
                 MESH_FORWARD_TAG, esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "listening for SLIP app-frame tag '%c'",
             MESH_FORWARD_TAG);
    return ESP_OK;
}
