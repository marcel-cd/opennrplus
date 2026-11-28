// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   dev_shell.h
 * @brief  esp_console UART shell — DEV ONLY.
 *
 * Adds an `enrol <serial> <claim_token>` command so firmware engineers
 * can drive enrolment without the Flutter app handy. The command runs
 * on the console task, so blocking HTTP is safe there.
 *
 * Gated by CONFIG_ONRP_DEV_SHELL (in turn gated by CONFIG_ONRP_GW_DEV).
 * If neither is set, dev_shell_init() compiles to a no-op.
 */
#ifndef DEV_SHELL_H
#define DEV_SHELL_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t dev_shell_init(void);

#ifdef __cplusplus
}
#endif

#endif /* DEV_SHELL_H */
