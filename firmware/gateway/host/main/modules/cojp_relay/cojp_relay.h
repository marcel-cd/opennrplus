// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * cojp_relay — opaque MQTT relay for the 6TiSCH CoJP+OSCORE
 * provisioning flow (RFC 9031).
 *
 * Bridges the mesh-side TinyFrame stream and the cloud MQTT broker.
 * OSCORE payloads are end-to-end-protected between leaf (pledge) and
 * cloud (JRC); this module routes opaque bytes — no security
 * awareness, no protocol parsing.
 *
 * Two inbound paths:
 *
 *   1. Direct pledge → gateway (single-hop). TinyFrame type 0x43.
 *      Source EUI-64 from the TSCH frame == pledge EUI-64.
 *      Downlink goes back unsecured (SLIP 'P' tag).
 *
 *   2. Pledge → joined-leaf JP-N → gateway (multi-hop). TinyFrame
 *      type 0x44 (TF_TYPE_JP_RELAY). Source EUI-64 from the TSCH
 *      frame == JP-N's EUI-64. The pledge's actual EUI-64 lives
 *      in the envelope prefix:
 *          [pledge_eui64 8 B][oscore_bytes ...]
 *      Downlink goes back via JP-N (SLIP 'D' tag, secured-K2,
 *      same envelope wrapping).
 *
 * Pending-table remembers which way each pledge came in so the
 * downlink can be routed back through the right path.
 *
 * Third path — cloud-initiated management to a bonded node
 * (proto/docs/cojp-mgmt.md): a `cojp_cmd` carrying a CoAP *request*
 * goes out as TinyFrame 0x45 over SLIP 'D' (secured K2) straight to
 * the topic EUI, bypassing the pending-table; the node's 0x45 answer
 * comes back on the same `cojp` topic as Join_Requests.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** TinyFrame type byte for direct pledge ↔ JP traffic (RFC 9031
 *  Join Request/Response carrying opaque OSCORE bytes). ASCII 'C'. */
#define COJP_TF_TYPE  0x43u

/** TinyFrame type byte for JP-N ↔ gateway relay (RFC 9031 §6
 *  Stateless Encapsulation). Payload format:
 *      [pledge_eui64 8 B][oscore_bytes ...]
 *  ASCII 'D' — 0x43+1. */
#define COJP_TF_TYPE_JP_RELAY  0x44u

/**
 * @brief Initialize the CoJP relay.
 *
 * Subscribes to the downlink MQTT topic `tb/<gw>/dev/+/cojp_cmd`
 * once the broker session is up (gated on CLOUD_EVENT_ENROLLED).
 * Provides the public uplink APIs for mesh_relay to call when it
 * sees a CoJP-typed TinyFrame.
 *
 * @return ESP_OK on success.
 */
esp_err_t cojp_relay_init(void);

/**
 * @brief Direct-from-pledge uplink (gateway-as-JP single-hop).
 *
 * Called by mesh_relay when a TinyFrame type=COJP_TF_TYPE arrives.
 * @p eui64 is both the link-layer source and the pledge's EUI-64.
 * Publishes the opaque OSCORE payload on
 * `tb/<gw>/dev/<eui64-hex>/cojp` and records a direct-route entry
 * in the pending-table so the matching `cojp_cmd` response goes
 * out unsecured via SLIP 'P'.
 */
void cojp_relay_handle_uplink(const uint8_t eui64[8],
                              const uint8_t *payload, size_t len);

/**
 * @brief JP-relay-envelope uplink from a joined-leaf JP (multi-hop).
 *
 * Called by mesh_relay when a TinyFrame
 * type=COJP_TF_TYPE_JP_RELAY arrives over the secured mesh.
 * The TF payload is `[pledge_eui64 8 B][oscore_bytes ...]`.
 *
 * Extracts the inner pledge EUI-64, publishes the OSCORE bytes on
 * `tb/<gw>/dev/<pledge_eui64-hex>/cojp`, and records
 * `(pledge_eui64 → jp_n_eui64)` in the pending-table so the
 * matching `cojp_cmd` response gets re-wrapped in the same
 * envelope and shipped back through @p jp_n_eui64 (secured K2,
 * SLIP 'D').
 *
 * @param jp_n_eui64  the JP-N's EUI-64 (link-layer source of
 *                    the inbound secured frame).
 * @param payload     TF payload (envelope).
 * @param len         total envelope length including the 8-byte
 *                    pledge_eui64 prefix.
 */
void cojp_relay_handle_jp_relay_uplink(const uint8_t jp_n_eui64[8],
                                       const uint8_t *payload,
                                       size_t len);

/**
 * @brief Management response from a bonded node (TinyFrame 0x45).
 *
 * Called by mesh_relay when a TinyFrame type=TF_TYPE_COJP_MGMT
 * arrives over the secured mesh. @p eui64 is the originating node
 * (IPv6 source, so correct across multiple hops). Publishes the
 * opaque OSCORE bytes on `tb/<gw>/dev/<eui64-hex>/cojp`; records no
 * pending route.
 */
void cojp_relay_handle_mgmt_uplink(const uint8_t eui64[8],
                                   const uint8_t *payload, size_t len);

#ifdef __cplusplus
}
#endif
