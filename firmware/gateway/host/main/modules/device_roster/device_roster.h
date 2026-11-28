// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * device_roster — gateway-side cache of the cloud's canonical
 * EUI-64 → hw_model mapping for every leaf in this gateway's
 * tenant.
 *
 * On CLOUD_EVENT_ENROLLED we subscribe (QoS 1, retained-aware) to
 * `tb/<gw-serial>/devices/roster`. The cloud rebuilds and re-publishes
 * the full roster (retained) every time the JRC commits a new leaf.
 * Broker semantics: a fresh subscribe replays the most-recent
 * retained payload immediately, so the gateway has the current
 * roster within one round-trip of every reconnect.
 *
 * What this still tracks: the per-leaf hw_model (1..255 hw-type
 * code, see shared/entities/hw-models.ts) so the mesh-OTA
 * orchestrator can target leaves by hardware variant, and the
 * node's 32-bit Long RD ID (on-air address, TS 103 636-4 4.2.3.2),
 * which the radio maps to the EUI-64. The
 * cloud-canonical device serial (`KLK-XXXXXX`) is no longer cached
 * on the gateway — the leaf sends its own serial to the cloud via
 * CoJP, and MQTT topic axes are eui64-hex-based throughout.
 *
 * Storage: binary blob in NVS (CFG_DEVICE_ROSTER) — parsed once on
 * receive, cached in RAM, persisted so lookups work immediately on
 * boot even before MQTT reconnects.
 *
 * EUI byte-order convention: MSB-first (matches Contiki linkaddr_t
 * and the `tb/<gw>/dev/<eui64hex>/cojp` topic axis). The cloud's
 * payload uses the same byte order; documented in the shared MQTT
 * payload schema (DeviceRosterEntry.eui64Hex).
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Host-side fleet bound: max leaves one gateway tracks. The radio-side
 * twin is ONRP_GW_FLEET_SIZE (radio/Kconfig, same 500 default) — the
 * two build systems can't share a Kconfig symbol, so keep them in
 * step manually. Other host modules holding per-leaf state (e.g.
 * leaf_data_cache) size their tables from this so the bounds can't
 * drift within the host. */
#define DEVICE_ROSTER_MAX_ENTRIES  500u

/**
 * @brief Initialize the roster cache and register the MQTT subscription.
 *
 * Loads any roster previously persisted in NVS into RAM (so lookups
 * resolve known EUIs immediately, before the broker session is up).
 * Subscribes to `tb/<serial>/devices/roster` on CLOUD_EVENT_ENROLLED
 * — same gating pattern as cojp_relay. On retained-message replay or
 * a fresh push from the cloud's JRC commit path, parses the payload,
 * validates against the schema, replaces the NVS blob, and refreshes
 * the RAM cache atomically.
 *
 * @return ESP_OK on success.
 */
esp_err_t device_roster_init(void);

/**
 * @brief Look up a leaf's hardware-variant code by EUI-64.
 *
 * Used by mesh OTA to scan the roster for every leaf matching a
 * MeshOtaStart's hw_model when expanding an ALL-mode rollout. The
 * hw_model code is also the mesh multicast group key.
 *
 * @param eui64         8-byte EUI-64 in MSB-first byte order.
 * @param out_hw_model  On success holds the leaf's 1..255 hw-type
 *                      code. 0 if the roster entry exists but its
 *                      hw_model is unset.
 * @return ESP_OK              — found, out_hw_model populated.
 *         ESP_ERR_NOT_FOUND   — no roster entry for this EUI.
 *         ESP_ERR_INVALID_ARG — null pointer.
 */
esp_err_t device_roster_lookup_hw_model(const uint8_t eui64[8],
                                        uint8_t *out_hw_model);

/**
 * @brief Visitor signature for device_roster_iter().
 *
 * Returns true to continue iteration, false to stop early.
 */
typedef bool (*device_roster_visit_fn)(const uint8_t eui64[8],
                                       uint8_t hw_model,
                                       uint32_t long_rd_id,
                                       void *user);

/**
 * @brief Iterate every cached (eui64, hw_model, long_rd_id) entry.
 *
 * Used by slip_fleet to dump the roster to the radio when it (re)starts.
 * Safe to call from any task.
 */
void device_roster_iter(device_roster_visit_fn visitor, void *user);

/**
 * @brief Called once per entry a roster push adds, changes or drops.
 *
 * @p removed: the entry left the roster (hw_model / long_rd_id are its
 * last values). Runs on the MQTT task, before the new roster replaces
 * the cache.
 */
typedef void (*device_roster_change_fn)(const uint8_t eui64[8],
                                        uint8_t hw_model,
                                        uint32_t long_rd_id,
                                        bool removed);

/** Register the single change listener (slip_fleet). NULL clears it. */
void device_roster_set_change_cb(device_roster_change_fn cb);

#ifdef __cplusplus
}
#endif
