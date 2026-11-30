// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * cojp_downlink.c — `cojp_cmd` from the cloud to the radio
 * (cojp_priv.h). Frames (doc/gateway/host-link.md):
 *
 *   [tag][target EUI-64 8 B][CVG endpoint 2 B, LE][payload]
 *
 *   Join Response, direct  → 'P' to the pledge, CoJP endpoint, the OSCORE
 *                            bytes (no MAC security: the radio takes `P`
 *                            frames from 4.3b on)
 *   Join Response, relayed → 'D' to the Join Proxy, CoJP relay endpoint,
 *                            the CBOR {pledge EUI-64, OSCORE} envelope
 *                            (framing/jp_relay_cbor.h; RFC 9031 6)
 *   management request     → 'D' to the bonded node, CoJP management
 *                            endpoint, the OSCORE bytes
 *
 * Delivery: the MAC HARQ per hop; end to end the CoAP layer inside OSCORE
 * retransmits (CON). The old wire's "QoS 1, exactly once" bit is CVG ARQ
 * (TS 103 636-5 6.2.10, service type 4) when it is built (doc/stack/dlc.md).
 */

#include <ctype.h>
#include <string.h>

#include "esp_log.h"

#include <onrp/cvg/ep.h>

#include "cojp_priv.h"
#include "framing/jp_relay_cbor.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "cojp_relay";

#define DOWNLINK_SLIP_TAG_PLEDGE   'P'
#define DOWNLINK_SLIP_TAG_SECURED  'D'
#define DOWNLINK_HDR               (1 + 8 + 2)
/* The header, the JP-relay CBOR overhead (<= 16 B) and 512 B of OSCORE. */
#define DOWNLINK_SLIP_PAYLOAD_MAX  (DOWNLINK_HDR + 16 + 512)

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

static void
ship_downlink(uint8_t slip_tag, const uint8_t target_eui64[8], uint16_t ep,
              const uint8_t *payload, size_t len)
{
    static uint8_t buf[DOWNLINK_SLIP_PAYLOAD_MAX];
    char eui_hex[17];

    if (len > sizeof(buf) - DOWNLINK_HDR) {
        ESP_LOGW(TAG, "drop: %u B do not fit a link frame", (unsigned)len);
        return;
    }
    buf[0] = slip_tag;
    memcpy(&buf[1], target_eui64, 8);
    buf[9]  = (uint8_t)(ep & 0xFF);
    buf[10] = (uint8_t)(ep >> 8);
    memcpy(&buf[DOWNLINK_HDR], payload, len);

    cojp_eui64_to_hex(target_eui64, eui_hex);
    esp_err_t err = slip_bridge_send(buf, DOWNLINK_HDR + len);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "→ radio '%c' %s endpoint 0x%04x, %u B",
                 slip_tag, eui_hex, ep, (unsigned)len);
    } else {
        ESP_LOGW(TAG, "slip_bridge_send failed: %s", esp_err_to_name(err));
    }
}

/* True if @p data is a CoAP request (code class 0, not Empty): a
 * management request (cloud = OSCORE client, outer CON 0.02), not a
 * Join_Response (piggybacked ACK, outer 2.04) — the mirror of how the
 * cloud splits the `cojp` uplink. The roster can't make this call: the
 * JRC publishes the retained roster with a new node *before* its
 * Join_Response. */
static bool
is_coap_request(const uint8_t *data, size_t len)
{
    if (len < 4) return false;
    if ((data[0] >> 6) != 1) return false;   /* CoAP version 1 */
    uint8_t code = data[1];
    return code != 0 && (code >> 5) == 0;
}

void
cojp_downlink_on_mqtt(const char *topic, size_t topic_len,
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
        /* Management request to a bonded node: MAC-secured 'D' on its own
         * endpoint, never via a pending entry (may be stale from the
         * node's own join). */
        ship_downlink(DOWNLINK_SLIP_TAG_SECURED, eui64, ONRP_CVG_EP_COJP_MGMT,
                      (const uint8_t *)data, data_len);
        return;
    }

    const struct cojp_pending *p = cojp_pending_lookup(eui64);
    if (!p) {
        ESP_LOGW(TAG, "drop: no pending route for pledge "
                      "%02x%02x…%02x%02x (TTL expired or never seen)",
                 eui64[0], eui64[1], eui64[6], eui64[7]);
        return;
    }

    if (p->is_direct) {
        /* Direct → the pledge over 'P', without MAC security. */
        ship_downlink(DOWNLINK_SLIP_TAG_PLEDGE, eui64, ONRP_CVG_EP_COJP,
                      (const uint8_t *)data, data_len);
        return;
    }
    /* Relayed → the Join Proxy over 'D' (MAC-secured), the CBOR envelope
     * it unwraps for the pledge. */
    static uint8_t envelope[16 + 512];
    int n = jp_relay_cbor_encode(envelope, sizeof(envelope), eui64,
                                 (const uint8_t *)data, data_len);
    if (n < 0) {
        ESP_LOGW(TAG, "drop: JP-relay encode failed (rc=%d, oscore=%u B)",
                 n, (unsigned)data_len);
        return;
    }
    ship_downlink(DOWNLINK_SLIP_TAG_SECURED, p->jp_n_eui64, ONRP_CVG_EP_COJP_RELAY,
                  envelope, (size_t)n);
}
