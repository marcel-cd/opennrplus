// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * cojp_relay — opaque MQTT relay for the CoJP + OSCORE join and
 * management flow (RFC 9031).
 *
 * Bridges the radio's CoJP endpoints (CVG, onrp/cvg/ep.h; mesh_relay
 * dispatches them) and the cloud's MQTT broker. The OSCORE payloads are
 * protected end to end between the node and the cloud (JRC); this module
 * routes opaque bytes — no security awareness, no protocol parsing.
 *
 *   1. Direct pledge → gateway (single hop), CoJP endpoint. The EUI-64 the
 *      radio names is the pledge's. Downlink back without MAC security
 *      (`P` frame; the radio takes it from 4.3b on).
 *   2. Pledge → joined node as Join Proxy → gateway (multi-hop, 4.5),
 *      CoJP relay endpoint. The EUI-64 is the Join Proxy's; the pledge's
 *      is inside the envelope: CBOR {pledge_eui64, oscore}
 *      (framing/jp_relay_cbor.h). Downlink back through the Join Proxy
 *      (`D` frame, MAC-secured, the same envelope).
 *   3. Cloud-initiated management to a bonded node
 *      (proto/docs/cojp-mgmt.md), CoJP management endpoint: a `cojp_cmd`
 *      carrying a CoAP *request* goes out as a `D` frame straight to the
 *      topic's EUI-64, bypassing the pending-table; the answer comes
 *      back on the same `cojp` topic as Join_Requests.
 *
 * A pending-table remembers which way each pledge came in so the
 * downlink can go back the same way.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the CoJP relay.
 *
 * Subscribes to the downlink MQTT topic `tb/<gw>/dev/+/cojp_cmd`
 * once the broker session is up (gated on CLOUD_EVENT_ENROLLED).
 * Provides the uplink calls mesh_relay makes for the CoJP endpoints.
 *
 * @return ESP_OK on success.
 */
esp_err_t cojp_relay_init(void);

/**
 * @brief Direct-from-pledge uplink (gateway as Join Proxy, single hop),
 *        CoJP endpoint.
 *
 * @p eui64 is the pledge's (as the radio names it: fleet table or pseudo
 * EUI-64). Publishes the opaque OSCORE payload on
 * `tb/<gw>/dev/<eui64-hex>/cojp` and records a direct route in the
 * pending-table, so the matching `cojp_cmd` response goes out as a `P`
 * frame (no MAC security).
 */
void cojp_relay_handle_uplink(const uint8_t eui64[8],
                              const uint8_t *payload, size_t len);

/**
 * @brief Relayed uplink from a joined node acting as Join Proxy
 *        (multi-hop, 4.5), CoJP relay endpoint.
 *
 * The payload is the CBOR envelope {pledge_eui64, oscore}
 * (framing/jp_relay_cbor.h). Publishes the OSCORE bytes on
 * `tb/<gw>/dev/<pledge_eui64-hex>/cojp` and records
 * `(pledge_eui64 → jp_n_eui64)`, so the matching `cojp_cmd` response is
 * wrapped the same way and goes back through @p jp_n_eui64 (`D` frame,
 * MAC-secured).
 *
 * @param jp_n_eui64  the Join Proxy's EUI-64 (the node the radio heard).
 * @param payload     the CBOR envelope.
 * @param len         its length.
 */
void cojp_relay_handle_jp_relay_uplink(const uint8_t jp_n_eui64[8],
                                       const uint8_t *payload,
                                       size_t len);

/**
 * @brief Management response from a bonded node, CoJP management
 *        endpoint.
 *
 * @p eui64 is the originating node. Publishes the opaque OSCORE bytes on
 * `tb/<gw>/dev/<eui64-hex>/cojp`; records no pending route.
 */
void cojp_relay_handle_mgmt_uplink(const uint8_t eui64[8],
                                   const uint8_t *payload, size_t len);

#ifdef __cplusplus
}
#endif
