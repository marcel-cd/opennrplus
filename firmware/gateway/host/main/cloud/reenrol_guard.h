// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   reenrol_guard.h
 * @brief  Detect persistent broker rejection → wipe cert → re-enrol.
 *
 * Implements gateway-firmware-contract §7.1 "Released → re-claim
 * auto-recovery". Tracks consecutive broker disconnects while the
 * gateway holds a cert; if the streak crosses the contract's
 * N=5 / ≥5-min threshold *between* successful broker sessions, wipes
 * cert + chain + key + cached broker host:port from NVS and reboots.
 * The persistent claim token + factory serial stay on disk, so the
 * next first-boot re-enrols under whoever's tenant claims the device
 * next — no operator intervention.
 *
 * Filtering rules (per contract §7.1 "Don't wipe on…"):
 *   - Skip while !identity_is_enrolled() — no cert means no streak.
 *   - Skip during NET_DOWN — reset on NET_UP. Pure network loss
 *     doesn't count toward the threshold.
 *   - The 5-minute floor naturally rejects transient flakes
 *     regardless of the streak length.
 */
#ifndef CLOUD_REENROL_GUARD_H
#define CLOUD_REENROL_GUARD_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t reenrol_guard_init(void);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_REENROL_GUARD_H */
