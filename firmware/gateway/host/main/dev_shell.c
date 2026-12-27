// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   dev_shell.c
 * @brief  esp_console-based dev shell — DEV ONLY.
 *
 * If CONFIG_ONRP_DEV_SHELL is not set, this file compiles to a
 * single no-op init function. The compile-time #error catches anyone
 * who tries to enable ONRP_DEV_SHELL alongside ONRP_GW_RELEASE.
 *
 * Command groups (all gated to dev builds), one file each:
 *   dev_shell_cloud.c   cloud, info, restart, crash, nvs-dump
 *   dev_shell_ping.c    ping <addr> [count]
 *   dev_shell_radio.c   radio-reset, radio-link, radio-net, radio-supervise
 *   dev_shell_net.c     net, net rekey
 *
 * Transport: UART0 (the board's CH340, /dev/ttyUSB*).
 */
#include "dev_shell.h"

#include "sdkconfig.h"

#if defined(CONFIG_ONRP_DEV_SHELL)

#  if !defined(CONFIG_ONRP_GW_DEV)
#    error "CONFIG_ONRP_DEV_SHELL is incompatible with non-dev builds"
#  endif

#include "dev_shell_priv.h"
#include "modules/join_server/join_server.h"

#include "esp_console.h"
#include "esp_log.h"

static const char *TAG = "dev_shell";

void dev_shell_register(const esp_console_cmd_t *cmds, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		ESP_ERROR_CHECK(esp_console_cmd_register(&cmds[i]));
	}
}

esp_err_t dev_shell_init(void)
{
	ESP_LOGW(TAG, "DEV SHELL ENABLED — UART transport (/dev/ttyUSB*)");

	esp_console_repl_t *repl = NULL;
	esp_console_repl_config_t repl_cfg = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
	repl_cfg.prompt = "gateway> ";

	esp_console_dev_uart_config_t hw_cfg =
		ESP_CONSOLE_DEV_UART_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_console_new_repl_uart(&hw_cfg, &repl_cfg, &repl));

	dev_shell_cloud_register();
	dev_shell_ping_register();
	dev_shell_radio_register();
	dev_shell_net_register();
	join_shell_register();
	esp_console_register_help_command();

	ESP_ERROR_CHECK(esp_console_start_repl(repl));
	return ESP_OK;
}

#else /* !CONFIG_ONRP_DEV_SHELL */

esp_err_t dev_shell_init(void)
{
	return ESP_OK;
}

#endif /* CONFIG_ONRP_DEV_SHELL */
