// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   cloud/fleet.h
 * @brief  Per-tenant mesh fleet identity — PAN ID + K2 link key.
 *
 * A "fleet" is one tenant's set of gateways and nodes sharing one
 * IEEE 802.15.4 PAN and one TSCH-LLSEC K2 link key. Cloud allocates
 * both at tenant creation and ships them to each gateway through the
 * enrol response (`/api/gateways/enrol` → `fleetId / fleetPan /
 * fleetK2Key`).
 *
 * Pre-enrol (or pre-allocation), `fleet_is_provisioned()` returns
 * false and `fleet_get_pan()` returns the well-known discovery PAN
 * so a fresh leaf can join over the IEEE K1 join key to run the
 * OnrpProvisioningHello ceremony.
 *
 * This module is just a typed facade over the NVS config registry
 * (CFG_FLEET_*). It does not push anything to the EFR — that
 * happens in the slip_bridge fleet-config control-frame path
 * (Phase A4).
 */
#ifndef CLOUD_FLEET_H
#define CLOUD_FLEET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/** Length of the TSCH-LLSEC K1/K2 link keys (AES-128). */
#define FLEET_K1_KEY_LEN 16
#define FLEET_K2_KEY_LEN 16

/** Well-known discovery PAN used by fresh leaves + un-provisioned
 *  gateways during the claim ceremony (the lab default from before
 *  per-fleet allocation). IETF 6TiSCH's K1 join key is broadcast on
 *  this PAN. */
#define FLEET_DISCOVERY_PAN 0xCAFEu

/** Read the assigned fleet ID. Returns 0 in *out when unset. */
esp_err_t fleet_get_id(uint32_t *out);

/** Read the assigned PAN. Returns FLEET_DISCOVERY_PAN in *out when
 *  unset so callers always have a usable value. */
esp_err_t fleet_get_pan(uint16_t *out);

/** Highest short address the cloud allocates (0x0001..0xEFFF); the
 *  cloud's counterpart is backend/src/gateways/short-addr.ts. */
#define FLEET_SHORT_ADDR_MAX 0xEFFFu

/** Read this gateway's 802.15.4 short address (enrol
 *  Fleet.gateway_short_addr). 0 in *out = none allocated — the EFR then
 *  keeps TSCH down. */
esp_err_t fleet_get_short_addr(uint16_t *out);

/** Copy the K1 link key (per-fleet EB MIC key) into `out`. `*valid`
 *  reports whether the fleet has been provisioned with a K1 (false →
 *  caller should fall back to contiki-ng's compile-time placeholder).
 *  K1 was added when the design pivoted from "K1 = IEEE well-known"
 *  to per-fleet keys delivered via CoJP+OSCORE (RFC 9031). */
esp_err_t fleet_get_k1_key(uint8_t out[FLEET_K1_KEY_LEN], bool *valid);

/** Copy the K2 link key into `out`. `*valid` reports whether the
 *  fleet has actually been provisioned with a K2 (false → caller
 *  should fall back to the compile-time placeholder). */
esp_err_t fleet_get_k2_key(uint8_t out[FLEET_K2_KEY_LEN], bool *valid);

/** True when both PAN and K2 are populated — i.e. the gateway is
 *  bound to a tenant fleet and should publish TSCH on that PAN with
 *  K2 encryption. */
bool fleet_is_provisioned(void);

/** Persist a fresh fleet allocation. Idempotent. Publishes a tybus
 *  event (FLEET_EVENT_UPDATED) so the slip_bridge fleet-config
 *  pusher can shuttle the new values to the EFR.
 *
 *  `k1` may be NULL — pre-CoJP cloud responses only carry K2; the
 *  K1 column gets populated once the cloud's CoJP/JRC path lands.
 *  When NULL, any previously-stored K1 is erased so the EFR falls
 *  back to the compile-time placeholder. */
esp_err_t fleet_set(uint32_t id, uint16_t pan, uint16_t short_addr,
                    const uint8_t *k1, size_t k1_len,
                    const uint8_t k2[FLEET_K2_KEY_LEN]);

/** Clear the fleet binding back to pre-enrol state (used by factory
 *  reset). Publishes FLEET_EVENT_UPDATED. */
esp_err_t fleet_clear(void);

#endif /* CLOUD_FLEET_H */
