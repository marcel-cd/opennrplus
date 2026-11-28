// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * cojp_relay.c — see cojp_relay.h.
 *
 * Two uplink entry points, one MQTT topic, two downlink dispatch
 * paths driven by a per-pledge pending-table.
 *
 *   Direct (gateway-as-JP, single-hop):
 *       Pledge TF(0x43) → mesh_relay → cojp_relay_handle_uplink()
 *           → publish on tb/<gw>/dev/<pledge_eui>/cojp
 *           → pending[pledge_eui] = {direct=true}
 *
 *   Multi-hop (joined leaf as JP-N):
 *       JP-N TF(0x44, [pledge_eui][oscore])  (secured K2)
 *           → mesh_relay → cojp_relay_handle_jp_relay_uplink()
 *           → publish on tb/<gw>/dev/<pledge_eui>/cojp (same topic)
 *           → pending[pledge_eui] = {jp_n_eui, direct=false}
 *
 *   Downlink response (cloud → leaf):
 *       MQTT tb/<gw>/dev/<pledge_eui>/cojp_cmd
 *           → lookup pending[pledge_eui]
 *           → direct  → TF(0x43) + SLIP 'P' to pledge (unsecured)
 *           → JP-relay → TF(0x44, [pledge_eui][oscore]) + SLIP 'D'
 *                        to jp_n_eui (secured K2 by EFR mesh_downlink)
 *
 *   Management (cloud → bonded node, proto/docs/cojp-mgmt.md):
 *       MQTT tb/<gw>/dev/<eui>/cojp_cmd carrying a CoAP request
 *           → TF(0x45) + SLIP 'D' to eui (secured K2), no pending lookup
 *       Node TF(0x45) → mesh_relay → cojp_relay_handle_mgmt_uplink()
 *           → publish on tb/<gw>/dev/<eui>/cojp (no pending entry)
 */

#include "cojp_relay.h"

#include <ctype.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "framing/jp_relay_cbor.h"
#include "framing/mesh_frame_flags.h"
#include "framing/tinyframe.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "cojp_relay";

/* SLIP tag bytes carrying gateway → EFR downlinks. 'P' is the
 * unsecured leg to the pledge (handled by mesh_pledge_downlink on
 * the EFR side); 'D' is the secured K2 leg to a joined leaf — a
 * JP-N or a node receiving a management request (handled by the
 * existing mesh_downlink). Both expect the wire format
 * [eui64 8 B][payload]. */
#define DOWNLINK_SLIP_TAG_PLEDGE   'P'
#define DOWNLINK_SLIP_TAG_SECURED  'D'

/* Sized for the worst-case downlink SLIP payload:
 *   1 B SLIP tag + 8 B target EUI-64 + 8 B mesh_frame v1 header +
 *   TinyFrame overhead (8 B SOF/LEN/TYPE/ID/CRC) + JP-Stateless-
 *   Encapsulation CBOR envelope (≤16 B fixed overhead: 1 B map header
 *   + 1 B key + 1 B bstr(8) tag + 8 B EUI + 1 B key + 3 B bstr length
 *   prefix for up to 64 KiB) + 512 B OSCORE. 512 B for OSCORE matches
 *   mesh_downlink / provisioning_downlink sizing. */
#define DOWNLINK_SLIP_PAYLOAD_MAX  (1 + 8 + 8 + TF_OVERHEAD + 16 + 512)

#define DOWNLINK_TOPIC  "dev/+/cojp_cmd"  /* below tb/<gw>/ */

/* Per-pledge pending-table.
 *
 * Entries are inserted on every uplink (which refreshes last_seen)
 * and consumed on the matching downlink. Lazily GC'd: lookups
 * skip expired entries; inserts reclaim the oldest slot. No locks
 * — cojp_relay is called from a single FreeRTOS task chain
 * (slip_rx → mesh_relay → cojp_relay; broker subscribe handler is
 * on the esp-mqtt task, but the lookups are short and tolerant of
 * a torn read since the worst case is "drop one downlink, leaf
 * retries"). */
#define COJP_PENDING_MAX      16
#define COJP_PENDING_TTL_US   (300ULL * 1000ULL * 1000ULL)  /* 5 min */

struct cojp_pending {
    uint8_t  pledge_eui64[8];
    uint8_t  jp_n_eui64[8];
    bool     is_direct;
    bool     used;
    int64_t  last_seen_us;
};

static struct cojp_pending s_pending[COJP_PENDING_MAX];
static bool  s_subscribed;

/* ------------------------------------------------------------------ */
/* Helpers                                                              */
/* ------------------------------------------------------------------ */

static void
eui64_to_hex(const uint8_t eui[8], char out[16])
{
    static const char kHex[] = "0123456789abcdef";
    for (int i = 0; i < 8; i++) {
        out[2 * i + 0] = kHex[(eui[i] >> 4) & 0x0F];
        out[2 * i + 1] = kHex[eui[i] & 0x0F];
    }
}

static bool
hex_to_eui64(const char *hex, size_t hex_len, uint8_t out[8])
{
    if (hex_len != 16) return false;
    for (int i = 0; i < 8; i++) {
        int hi = hex[2 * i + 0];
        int lo = hex[2 * i + 1];
        if (!isxdigit(hi) || !isxdigit(lo)) return false;
        int hiv = hi <= '9' ? hi - '0' : (hi & ~0x20) - 'A' + 10;
        int lov = lo <= '9' ? lo - '0' : (lo & ~0x20) - 'A' + 10;
        out[i] = (uint8_t)((hiv << 4) | lov);
    }
    return true;
}

static bool
parse_eui64_from_topic(const char *topic, size_t topic_len, uint8_t out[8])
{
    static const char kDev[] = "/dev/";
    const char *p = NULL;
    for (size_t i = 0; i + sizeof(kDev) - 1 <= topic_len; i++) {
        if (memcmp(&topic[i], kDev, sizeof(kDev) - 1) == 0) {
            p = &topic[i + sizeof(kDev) - 1];
            break;
        }
    }
    if (!p) return false;
    size_t remaining = topic_len - (size_t)(p - topic);
    if (remaining < 16 + 1 || p[16] != '/') return false;
    return hex_to_eui64(p, 16, out);
}

/* ------------------------------------------------------------------ */
/* Pending-table                                                        */
/* ------------------------------------------------------------------ */

static void
pending_remember(const uint8_t pledge_eui64[8],
                 const uint8_t jp_n_eui64_or_null[8],
                 bool is_direct)
{
    int64_t now = esp_timer_get_time();
    int oldest = 0;
    int64_t oldest_seen = INT64_MAX;

    for (int i = 0; i < COJP_PENDING_MAX; i++) {
        if (s_pending[i].used &&
            memcmp(s_pending[i].pledge_eui64, pledge_eui64, 8) == 0) {
            /* Refresh in place. The route may have changed if the
             * pledge moved (e.g. roamed to a different JP-N), so
             * overwrite the path fields too. */
            s_pending[i].is_direct  = is_direct;
            if (jp_n_eui64_or_null) {
                memcpy(s_pending[i].jp_n_eui64, jp_n_eui64_or_null, 8);
            } else {
                memset(s_pending[i].jp_n_eui64, 0, 8);
            }
            s_pending[i].last_seen_us = now;
            return;
        }
        if (!s_pending[i].used ||
            (now - s_pending[i].last_seen_us > (int64_t)COJP_PENDING_TTL_US)) {
            oldest = i;
            oldest_seen = 0;  /* prefer empty/expired slots */
            break;
        }
        if (s_pending[i].last_seen_us < oldest_seen) {
            oldest_seen = s_pending[i].last_seen_us;
            oldest = i;
        }
    }

    memcpy(s_pending[oldest].pledge_eui64, pledge_eui64, 8);
    if (jp_n_eui64_or_null) {
        memcpy(s_pending[oldest].jp_n_eui64, jp_n_eui64_or_null, 8);
    } else {
        memset(s_pending[oldest].jp_n_eui64, 0, 8);
    }
    s_pending[oldest].is_direct    = is_direct;
    s_pending[oldest].used         = true;
    s_pending[oldest].last_seen_us = now;
}

/* Returns a pointer to the matching pending entry, or NULL if not
 * found / expired. Pointer remains valid until the next
 * pending_remember() call. */
static const struct cojp_pending *
pending_lookup(const uint8_t pledge_eui64[8])
{
    int64_t now = esp_timer_get_time();
    for (int i = 0; i < COJP_PENDING_MAX; i++) {
        if (!s_pending[i].used) continue;
        if (memcmp(s_pending[i].pledge_eui64, pledge_eui64, 8) != 0) continue;
        if (now - s_pending[i].last_seen_us > (int64_t)COJP_PENDING_TTL_US) {
            s_pending[i].used = false;
            return NULL;
        }
        return &s_pending[i];
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Uplink                                                               */
/* ------------------------------------------------------------------ */

/* Publish a CoJP uplink (opaque OSCORE bytes) on the per-pledge
 * topic. Used by both direct and JP-relay paths — the only
 * difference between them is what gets recorded in pending. */
static void
publish_uplink(const uint8_t pledge_eui64[8],
               const uint8_t *payload, size_t len)
{
    char eui_hex[17];
    eui64_to_hex(pledge_eui64, eui_hex);
    eui_hex[16] = '\0';

    char suffix[40];
    int n = snprintf(suffix, sizeof(suffix), "dev/%s/cojp", eui_hex);
    if (n < 0 || n >= (int)sizeof(suffix)) {
        ESP_LOGW(TAG, "topic suffix overflow");
        return;
    }

    int id = mqtt_publish_tb_raw(suffix, payload, len);
    if (id >= 0) {
        ESP_LOGI(TAG, "→ tb/<gw>/%s raw id=%d (%u B)",
                 suffix, id, (unsigned)len);
    } else {
        ESP_LOGD(TAG, "publish skipped (broker offline): %s (%u B)",
                 suffix, (unsigned)len);
    }
}

void
cojp_relay_handle_uplink(const uint8_t eui64[8],
                         const uint8_t *payload, size_t len)
{
    pending_remember(eui64, /*jp_n=*/NULL, /*is_direct=*/true);
    publish_uplink(eui64, payload, len);
}

void
cojp_relay_handle_jp_relay_uplink(const uint8_t jp_n_eui64[8],
                                  const uint8_t *payload, size_t len)
{
    /* TF 0x44 payload is the JP-Stateless-Encapsulation CBOR envelope
     * defined in framing/jp_relay_cbor.h — a 2-entry map carrying the
     * pledge EUI-64 and the OSCORE-protected CoAP bytes. The leaf-side
     * encoder is zcbor-backed, same wire shape. */
    uint8_t        pledge_eui64[JP_RELAY_EUI64_LEN];
    const uint8_t *oscore     = NULL;
    size_t         oscore_len = 0;

    int rc = jp_relay_cbor_decode(payload, len,
                                  pledge_eui64, &oscore, &oscore_len);
    if (rc != 0) {
        /* Most likely cause: leaf-side encoder/version skew or a stray
         * publisher writing bare-bytes on TF 0x44. Surface the leading
         * payload bytes so a framing mismatch self-identifies in the
         * log without needing a hex capture. */
        ESP_LOGW(TAG, "drop JP-relay TF 0x44: cbor decode rc=%d, len=%u, "
                      "head=%02x %02x %02x %02x",
                 rc, (unsigned)len,
                 len > 0 ? payload[0] : 0,
                 len > 1 ? payload[1] : 0,
                 len > 2 ? payload[2] : 0,
                 len > 3 ? payload[3] : 0);
        return;
    }

    pending_remember(pledge_eui64, jp_n_eui64, /*is_direct=*/false);

    ESP_LOGI(TAG, "JP-relay uplink: jp=%02x%02x…%02x%02x  "
                  "pledge=%02x%02x…%02x%02x  oscore=%u B",
             jp_n_eui64[0], jp_n_eui64[1], jp_n_eui64[6], jp_n_eui64[7],
             pledge_eui64[0], pledge_eui64[1],
             pledge_eui64[6], pledge_eui64[7],
             (unsigned)oscore_len);

    publish_uplink(pledge_eui64, oscore, oscore_len);
}

void
cojp_relay_handle_mgmt_uplink(const uint8_t eui64[8],
                              const uint8_t *payload, size_t len)
{
    /* No pending_remember(): this node is bonded, and a direct entry
     * would point a later downlink at the unsecured pledge path. */
    publish_uplink(eui64, payload, len);
}

/* ------------------------------------------------------------------ */
/* Downlink                                                             */
/* ------------------------------------------------------------------ */

/* mesh_frame v1 wire-format constants — the leaf-side mesh_frame
 * module holds the canonical definition. Reproduced here (rather
 * than including a header) so cojp_relay doesn't depend on the
 * leaf-side codebase. mesh_relay.c carries the
 * same constants for the inbound direction. */
#define MESH_FRAME_HDR_SIZE         8
#define MESH_FRAME_VERSION          0x01u
#define MESH_FRAME_TYPE_TINYFRAME   16u
#define MESH_FRAME_GROUP_UNICAST    0x00u

static uint16_t s_mesh_frame_seq;

/* Build a SLIP frame [tag][target_eui64 8 B][mesh_frame v1 hdr 8 B][TF bytes]
 * and ship it to the EFR. Used by the direct (tag='P', TF type 0x43,
 * payload=oscore), JP-relay (tag='D', TF type 0x44, payload=
 * [pledge_eui64][oscore]) and management (tag='D', TF type 0x45,
 * payload=oscore) downlink paths.
 *
 * The mesh_frame v1 wrapper exists so the leaf's mesh_frame::on_recv
 * dispatches the bytes to its TINYFRAME/UNICAST listener through the
 * same code path it uses for normal peer-to-peer TF traffic. Without
 * the wrapper the leaf would hit its bare-TF fallback path (data[0] ==
 * TF_SOF) — which exists for backward compat but routes through a
 * different dispatcher and doesn't reach the CoJP discovery handler
 * on every leaf build. Wrapping makes the wire format symmetric with
 * the leaf-→-gateway direction (mesh_relay strips the same wrapper
 * inbound), so the same TF listener handles both directions. */
static void
ship_downlink(uint8_t slip_tag, const uint8_t target_eui64[8],
              uint8_t tf_type, const uint8_t *tf_payload, size_t tf_payload_len)
{
    static uint8_t buf[DOWNLINK_SLIP_PAYLOAD_MAX];
    const size_t hdr      = 1 + 8;                              /* [tag][eui64] */
    const size_t mf_off   = hdr;                                /* mesh_frame v1 hdr starts here */
    const size_t tf_off   = mf_off + MESH_FRAME_HDR_SIZE;       /* TF bytes start after v1 hdr */

    if (tf_off >= sizeof(buf)) {
        ESP_LOGW(TAG, "buf too small for mesh_frame v1 header");
        return;
    }
    int tf_n = tf_encode(tf_type, tf_next_id(),
                         tf_payload, tf_payload_len,
                         &buf[tf_off], sizeof(buf) - tf_off);
    if (tf_n < 0) {
        ESP_LOGW(TAG, "tf_encode failed: %d (type=0x%02x, len=%u)",
                 tf_n, tf_type, (unsigned)tf_payload_len);
        return;
    }

    /* SLIP framing: tag + target EUI-64 prefix consumed by EFR's
     * mesh_pledge_downlink / mesh_downlink before they hit the air. */
    buf[0] = slip_tag;
    memcpy(&buf[1], target_eui64, 8);

    /* mesh_frame v1 header (little-endian seq + payload_len) — same
     * layout as the leaf-side mesh_frame header packer. */
    buf[mf_off + 0] = MESH_FRAME_VERSION;
    buf[mf_off + 1] = MESH_FRAME_TYPE_TINYFRAME;
    buf[mf_off + 2] = MESH_FRAME_GROUP_UNICAST;
    /* QoS 1 only K2-secured ('D': JP relay, management). A pledge ('P')
     * can't send a QoS ACK the network accepts, and the EFR doesn't
     * retry 'P' frames — CoJP's own Join_Request retry covers loss. */
    buf[mf_off + 3] = (slip_tag == 'P') ? MESH_FRAME_QOS_0 : MESH_FRAME_QOS_1;
    uint16_t seq = ++s_mesh_frame_seq;
    buf[mf_off + 4] = (uint8_t)(seq & 0xFF);
    buf[mf_off + 5] = (uint8_t)((seq >> 8) & 0xFF);
    buf[mf_off + 6] = (uint8_t)((unsigned)tf_n & 0xFF);
    buf[mf_off + 7] = (uint8_t)(((unsigned)tf_n >> 8) & 0xFF);

    size_t total = tf_off + (size_t)tf_n;
    esp_err_t err = slip_bridge_send(buf, total);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "→ EFR '%c' eui=%02x%02x…%02x%02x  v1+TF(0x%02x)=%u B",
                 slip_tag,
                 target_eui64[0], target_eui64[1],
                 target_eui64[6], target_eui64[7],
                 tf_type, (unsigned)(MESH_FRAME_HDR_SIZE + (size_t)tf_n));
    } else {
        ESP_LOGW(TAG, "slip_bridge_send failed: %s", esp_err_to_name(err));
    }
}

/* True if @p data is a CoAP request (code class 0, not Empty).
 *
 * This tells a management request (cloud = OSCORE client, outer CON
 * 0.02) from a Join_Response (piggybacked ACK, outer 2.04) — the
 * mirror of how the cloud splits the `cojp` uplink. The roster can't
 * make this call: the JRC publishes the retained roster with a new
 * leaf *before* its Join_Response. */
static bool
is_coap_request(const uint8_t *data, size_t len)
{
    if (len < 4) return false;
    if ((data[0] >> 6) != 1) return false;   /* CoAP version 1 */
    uint8_t code = data[1];
    return code != 0 && (code >> 5) == 0;
}

static void
on_downlink(const char *topic, size_t topic_len,
            const void *data, size_t data_len, void *user)
{
    (void)user;

    uint8_t eui64[8];
    if (!parse_eui64_from_topic(topic, topic_len, eui64)) {
        ESP_LOGW(TAG, "drop: can't parse EUI-64 from topic %.*s",
                 (int)topic_len, topic);
        return;
    }

    if (is_coap_request((const uint8_t *)data, data_len)) {
        /* Management request to a bonded node. K2-secured 'D', never
         * 'P'/0x43 — a bonded node relays any 0x43 as a JP — and
         * never via a pending entry, which may be stale from the
         * node's own join. */
        ship_downlink(DOWNLINK_SLIP_TAG_SECURED, eui64,
                      TF_TYPE_COJP_MGMT,
                      (const uint8_t *)data, data_len);
        return;
    }

    const struct cojp_pending *p = pending_lookup(eui64);
    if (!p) {
        ESP_LOGW(TAG, "drop: no pending route for pledge "
                      "%02x%02x…%02x%02x (TTL expired or never seen)",
                 eui64[0], eui64[1], eui64[6], eui64[7]);
        return;
    }

    if (p->is_direct) {
        /* Direct → pledge over SLIP 'P', unsecured. TinyFrame
         * carries the raw OSCORE bytes; pledge decodes the TF
         * envelope and feeds to its OSCORE handler. */
        ship_downlink(DOWNLINK_SLIP_TAG_PLEDGE, eui64,
                      COJP_TF_TYPE,
                      (const uint8_t *)data, data_len);
    } else {
        /* Multi-hop → JP-N over SLIP 'D', secured K2. TinyFrame
         * type 0x44 with the JP-Stateless-Encapsulation envelope —
         * the CBOR map defined in framing/jp_relay_cbor.h, symmetric
         * with the JP-N's decoder. The
         * JP-N decodes the envelope and ships the inner OSCORE to
         * the pledge over its own unsecured TSCH unicast. */
        static uint8_t envelope[16 + 512];
        int n = jp_relay_cbor_encode(envelope, sizeof(envelope), eui64,
                                     (const uint8_t *)data, data_len);
        if (n < 0) {
            ESP_LOGW(TAG, "drop: JP-relay encode failed (rc=%d, oscore=%u B)",
                     n, (unsigned)data_len);
            return;
        }

        ship_downlink(DOWNLINK_SLIP_TAG_SECURED, p->jp_n_eui64,
                      COJP_TF_TYPE_JP_RELAY,
                      envelope, (size_t)n);
    }
}

/* ------------------------------------------------------------------ */
/* Init                                                                 */
/* ------------------------------------------------------------------ */

static esp_err_t
register_subscription(void)
{
    if (s_subscribed) return ESP_OK;
    /* mqtt fills in tb/<serial>/ on every connect, so a re-enrol under
     * a new serial needs nothing here. */
    esp_err_t err = mqtt_subscribe_tb(DOWNLINK_TOPIC, /*qos=*/1,
                                      on_downlink, NULL);
    if (err != ESP_OK) return err;
    s_subscribed = true;
    return ESP_OK;
}

static void
on_enrolled(const TyBusEvent *e)
{
    (void)e;
    (void)register_subscription();
}

static const TyBusStateTableRow kTable[] = {
    { NULL, CLOUD_EVENT_ENROLLED, NULL, on_enrolled, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
    "cojp_relay", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t
cojp_relay_init(void)
{
    tyBusSubscribe(&s_sub);

    if (identity_is_enrolled()) {
        (void)register_subscription();
    }
    ESP_LOGI(TAG, "armed (TF 0x%02x direct / 0x%02x JP-relay / 0x%02x mgmt; "
                  "downlink: SLIP '%c' pledge / SLIP '%c' JP-N + mgmt; "
                  "will subscribe to tb/<gw>/%s when enrolled)",
             COJP_TF_TYPE, COJP_TF_TYPE_JP_RELAY, TF_TYPE_COJP_MGMT,
             DOWNLINK_SLIP_TAG_PLEDGE, DOWNLINK_SLIP_TAG_SECURED,
             DOWNLINK_TOPIC);
    return ESP_OK;
}
