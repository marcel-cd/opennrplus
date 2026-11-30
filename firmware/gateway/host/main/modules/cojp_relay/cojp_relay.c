// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * cojp_relay.c — see cojp_relay.h. Uplinks, the subscription and init;
 * the downlink: cojp_downlink.c; the pending-table: cojp_pending.c.
 *
 *   Direct (gateway as Join Proxy, single hop):
 *       pledge, CoJP endpoint → mesh_relay → cojp_relay_handle_uplink()
 *           → publish on tb/<gw>/dev/<pledge_eui>/cojp
 *           → pending[pledge_eui] = {direct}
 *
 *   Relayed (a joined node as Join Proxy, multi-hop, 4.5):
 *       Join Proxy, CoJP relay endpoint, {pledge_eui, oscore}
 *           → mesh_relay → cojp_relay_handle_jp_relay_uplink()
 *           → publish on tb/<gw>/dev/<pledge_eui>/cojp (same topic)
 *           → pending[pledge_eui] = {jp_n_eui}
 *
 *   Management (cloud → bonded node, proto/docs/cojp-mgmt.md):
 *       node, CoJP management endpoint → mesh_relay →
 *       cojp_relay_handle_mgmt_uplink() → publish on .../cojp, no
 *       pending entry
 */

#include "cojp_relay.h"

#include <string.h>

#include "esp_log.h"

#include <onrp/cvg/ep.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "cojp_priv.h"
#include "framing/jp_relay_cbor.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "cojp_relay";

#define DOWNLINK_TOPIC  "dev/+/cojp_cmd"  /* below tb/<gw>/ */

static bool s_subscribed;

void
cojp_eui64_to_hex(const uint8_t eui[8], char out[17])
{
    static const char kHex[] = "0123456789abcdef";
    for (int i = 0; i < 8; i++) {
        out[2 * i + 0] = kHex[(eui[i] >> 4) & 0x0F];
        out[2 * i + 1] = kHex[eui[i] & 0x0F];
    }
    out[16] = '\0';
}

/* Publish a CoJP uplink (opaque OSCORE bytes) on the per-pledge topic.
 * Used by all paths — they differ in what gets recorded in pending. */
static void
publish_uplink(const uint8_t pledge_eui64[8],
               const uint8_t *payload, size_t len)
{
    char eui_hex[17];
    cojp_eui64_to_hex(pledge_eui64, eui_hex);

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
    cojp_pending_remember(eui64, /*jp_n=*/NULL, /*is_direct=*/true);
    publish_uplink(eui64, payload, len);
}

void
cojp_relay_handle_jp_relay_uplink(const uint8_t jp_n_eui64[8],
                                  const uint8_t *payload, size_t len)
{
    /* The payload is the RFC 9031 6 stateless-encapsulation CBOR envelope
     * (framing/jp_relay_cbor.h): the pledge's EUI-64 and its OSCORE
     * bytes. */
    uint8_t        pledge_eui64[JP_RELAY_EUI64_LEN];
    const uint8_t *oscore     = NULL;
    size_t         oscore_len = 0;

    int rc = jp_relay_cbor_decode(payload, len,
                                  pledge_eui64, &oscore, &oscore_len);
    if (rc != 0) {
        /* Surface the leading bytes so a framing mismatch identifies
         * itself in the log. */
        ESP_LOGW(TAG, "drop CoJP relay: cbor decode rc=%d, len=%u, "
                      "head=%02x %02x %02x %02x",
                 rc, (unsigned)len,
                 len > 0 ? payload[0] : 0,
                 len > 1 ? payload[1] : 0,
                 len > 2 ? payload[2] : 0,
                 len > 3 ? payload[3] : 0);
        return;
    }

    cojp_pending_remember(pledge_eui64, jp_n_eui64, /*is_direct=*/false);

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
    /* No pending entry: this node is bonded, and a direct entry would
     * point a later downlink at the pledge path without MAC security. */
    publish_uplink(eui64, payload, len);
}

static esp_err_t
register_subscription(void)
{
    if (s_subscribed) return ESP_OK;
    /* mqtt fills in tb/<serial>/ on every connect, so a re-enrol under
     * a new serial needs nothing here. */
    esp_err_t err = mqtt_subscribe_tb(DOWNLINK_TOPIC, /*qos=*/1,
                                      cojp_downlink_on_mqtt, NULL);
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
    ESP_LOGI(TAG, "armed (CVG endpoints 0x%04x CoJP / 0x%04x management / 0x%04x relay; "
                  "downlink: 'P' pledge, 'D' Join Proxy + management; "
                  "subscribes to tb/<gw>/%s when enrolled)",
             ONRP_CVG_EP_COJP, ONRP_CVG_EP_COJP_MGMT, ONRP_CVG_EP_COJP_RELAY,
             DOWNLINK_TOPIC);
    return ESP_OK;
}
