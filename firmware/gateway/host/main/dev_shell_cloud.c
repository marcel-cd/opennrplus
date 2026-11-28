// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   dev_shell_cloud.c
 * @brief  Dev shell: identity and enrolment commands — DEV ONLY.
 *
 *   enrol <serial> <token>   spawn worker, run gateway_enrol(...)
 *   info                     dump identity state (serial, fp, broker, …)
 *   reset-enrol              wipe cert + chain + key so next boot re-enrols
 *   restart                  esp_restart() with 100 ms grace for log flush
 *   nvs-dump                 print every config registry entry (secrets masked)
 */
#include "sdkconfig.h"

#if defined(CONFIG_ONRP_DEV_SHELL)

#include "dev_shell_priv.h"

#include "cloud/enrol.h"
#include "cloud/identity.h"
#include "config/config.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "dev_shell";

typedef struct {
	char serial[16];
	char token [20];
} enrol_args_t;

static void enrol_worker(void *arg)
{
	enrol_args_t *a = arg;
	ESP_LOGI(TAG, "enrol worker started");
	int rc = gateway_enrol(a->serial, a->token);
	ESP_LOGI(TAG, "enrol worker done: rc=%d (%s)",
	         rc, gateway_enrol_strerror(rc));
	free(a);
	vTaskDelete(NULL);
}

static int cmd_enrol(int argc, char **argv)
{
	if (argc != 3) {
		printf("usage: enrol <serial> <claim_token>\n");
		return 1;
	}
	enrol_args_t *a = malloc(sizeof(*a));
	if (!a) {
		printf("OOM\n");
		return 1;
	}
	strlcpy(a->serial, argv[1], sizeof(a->serial));
	strlcpy(a->token,  argv[2], sizeof(a->token));

	BaseType_t ok = xTaskCreate(enrol_worker, "enrol",
	                            /*stack=*/16 * 1024, a,
	                            tskIDLE_PRIORITY + 3, NULL);
	if (ok != pdPASS) {
		free(a);
		printf("xTaskCreate failed\n");
		return 1;
	}
	printf("enrol started for serial=%s — watch the log\n", a->serial);
	return 0;
}

static int cmd_info(int argc, char **argv)
{
	(void)argc; (void)argv;
	char serial[33] = {0};
	char fp    [65] = {0};
	char host  [65] = {0};
	char until [33] = {0};
	bool committed = false;
	uint16_t port = 0;

	(void)identity_get_serial         (serial, sizeof(serial));
	(void)identity_get_cert_fingerprint(fp,    sizeof(fp));
	(void)identity_get_broker_host    (host,  sizeof(host));
	(void)identity_get_broker_port    (&port);
	(void)config_get_str(CFG_CLOUD_CERT_VALID_UNTIL,
	                     until, sizeof(until), NULL);
	(void)config_get_bool(CFG_COMMISSIONED, &committed);

	printf("identity\n");
	printf("  serial         %s\n", serial[0] ? serial : "(unset)");
	printf("  enrolled       %s\n",
	       identity_is_enrolled() ? "yes" : "no");
	printf("  cert fp        %s\n", fp[0] ? fp : "(unset)");
	printf("  cert validity  %s\n", until[0] ? until : "(unset)");
	printf("  broker         %s:%u\n",
	       host[0] ? host : "(unset)", port);
	printf("  commissioned   %s\n", committed ? "yes" : "no");
	printf("  firmware       %s\n", CONFIG_ONRP_GW_FIRMWARE_VERSION);
	return 0;
}

static int cmd_reset_enrol(int argc, char **argv)
{
	(void)argc; (void)argv;
	(void)config_erase(CFG_CLOUD_CERT_PEM);
	(void)config_erase(CFG_CLOUD_CHAIN_PEM);
	(void)config_erase(CFG_CLOUD_PRIV_KEY_PEM);
	(void)config_erase(CFG_CLOUD_BROKER_HOST);
	(void)config_erase(CFG_CLOUD_BROKER_PORT);
	(void)config_erase(CFG_CLOUD_CERT_FINGERPRINT);
	(void)config_erase(CFG_CLOUD_CERT_VALID_UNTIL);
	(void)config_erase(CFG_FACTORY_CLAIM_TOKEN);
	printf("cleared cert + chain + key + claim token; restart to re-enrol\n");
	return 0;
}

static int cmd_restart(int argc, char **argv)
{
	(void)argc; (void)argv;
	printf("restarting…\n");
	fflush(stdout);
	vTaskDelay(pdMS_TO_TICKS(100));   /* let stdout drain */
	esp_restart();
	return 0;
}

static int cmd_nvs_dump(int argc, char **argv)
{
	(void)argc; (void)argv;
	config_dump();
	return 0;
}

void dev_shell_cloud_register(void)
{
	static const esp_console_cmd_t cmds[] = {
		{ .command = "enrol",
		  .help    = "enrol <serial> <claim_token> — drive cloud enrolment",
		  .hint    = "<serial> <claim_token>",
		  .func    = cmd_enrol },
		{ .command = "info",
		  .help    = "show current identity state",
		  .func    = cmd_info },
		{ .command = "reset-enrol",
		  .help    = "wipe cert + chain + key + claim token (re-enrol on next boot)",
		  .func    = cmd_reset_enrol },
		{ .command = "restart",
		  .help    = "soft restart the gateway",
		  .func    = cmd_restart },
		{ .command = "nvs-dump",
		  .help    = "print every config registry entry (secrets masked)",
		  .func    = cmd_nvs_dump },
	};
	dev_shell_register(cmds, sizeof(cmds) / sizeof(cmds[0]));
}

#endif /* CONFIG_ONRP_DEV_SHELL */
