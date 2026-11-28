// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   auto_enrol.h
 * @brief  Kconfig-driven auto-enrolment, dev only.
 *
 * Subscribes to NET_EVENT_UP. On the first one, if both
 * CONFIG_ONRP_DEV_AUTO_ENROL_SERIAL and CONFIG_ONRP_DEV_AUTO_ENROL_TOKEN
 * are non-empty AND the gateway is not yet enrolled, spawns a
 * 16 KB worker that calls gateway_enrol() with those values.
 *
 * Compiles to a no-op in release builds.
 */
#ifndef CLOUD_AUTO_ENROL_H
#define CLOUD_AUTO_ENROL_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t auto_enrol_init(void);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_AUTO_ENROL_H */
