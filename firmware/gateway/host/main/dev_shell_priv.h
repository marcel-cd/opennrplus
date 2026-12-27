// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   dev_shell_priv.h
 * @brief  Dev shell internals: each command group registers itself.
 */
#pragma once

#include "esp_console.h"
#include "esp_err.h"

/** Register a table of commands (ESP_ERROR_CHECK on each). */
void dev_shell_register(const esp_console_cmd_t *cmds, size_t n);

/** cloud, info, restart, crash, nvs-dump (dev_shell_cloud.c). */
void dev_shell_cloud_register(void);

/** ping (dev_shell_ping.c). */
void dev_shell_ping_register(void);

/** radio-reset, radio-link, radio-net, radio-supervise (dev_shell_radio.c). */
void dev_shell_radio_register(void);

/** net, net rekey (dev_shell_net.c). */
void dev_shell_net_register(void);
