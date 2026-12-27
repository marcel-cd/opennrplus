// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   dev_shell_cloud.c
 * @brief  Dev shell: the gateway and its cloud — DEV ONLY.
 *
 *   cloud                        what the gateway is doing, its
 *                                fingerprint, code and cloud, and the
 *                                cloud it belongs to
 *   cloud check                  ask the cloud now where the gateway
 *                                stands (hello_check())
 *   cloud forget                 let the gateway go from its cloud, as
 *                                the setup page's Disconnect: certificate,
 *                                code, pin and that cloud's network
 *   cloud pair <address> <code>  a cloud's address and a pairing code,
 *                                as the setup page's form
 *   cloud accept <address>       the cloud at this address may add the
 *                                gateway, for ten minutes: as Accept on
 *                                the setup page; whoever is at the cable
 *                                is at the gateway
 *   info                         dump identity state (code, cert, broker, …)
 *   restart                      esp_restart() with 100 ms grace for log flush
 *   crash                        abort() on purpose: the start after it
 *                                reports the crash's note to the cloud
 *                                (modules/boot_event/crash_hook.c)
 *   nvs-dump                     print every config registry entry (secrets masked)
 */
#include "modules/net/net.h"
#include "sdkconfig.h"

#if defined(CONFIG_ONRP_DEV_SHELL)

#include <stdlib.h>

#include "dev_shell_priv.h"

#include "cloud/cloud_url.h"
#include "cloud/discover.h"
#include "cloud/hello.h"
#include "cloud/identity.h"
#include "config/config.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "keystore/keystore.h"
#include "modules/join_server/join_registry.h"

#include <stdio.h>
#include <string.h>

static void cloud_show(void)
{
	char text[HELLO_TEXT_MAX];
	char url[CLOUD_URL_MAX];
	char code[17] = {0};
	char host[65] = {0};
	uint16_t port = 0;

	hello_state_text(text, sizeof(text));
	hello_cloud_url(url, sizeof(url));
	(void)identity_get_code(code, sizeof(code));
	printf("state        %s\n", text);
	printf("fingerprint  %s\n", keystore_fingerprint());
	printf("code         %s\n", code[0] ? code : "(none: not added to a cloud)");
	if (url[0] != '\0') {
		printf("cloud        %s\n", url);
	} else if (identity_is_enrolled()) {
		/* Added before this start: no hello was said, the broker is
		 * what is left of the cloud's address. */
		(void)identity_get_broker_host(host, sizeof(host));
		(void)identity_get_broker_port(&port);
		printf("cloud        its broker: %s:%u\n", host, port);
	} else {
		printf("cloud        (none found yet)\n");
	}
	/* The pin: whose certificates it takes, added there or not. */
	url[0] = '\0';
	(void)identity_get_cloud_url(url, sizeof(url));
	if (identity_has_pin()) {
		printf("belongs to   %s%s\n", url[0] != '\0' ? url : "a cloud (address not kept)",
		       identity_is_enrolled() ? "" : " (not listed there now)");
	} else {
		printf("belongs to   (no cloud: %s)\n",
		       join_registry_is_empty()
			       ? "any may add it"
			       : "it has nodes, a person accepts the one that may add it");
	}
	if (hello_offer(url, sizeof(url))) {
		printf("waiting      %s wants to add it: `cloud accept %s` if it is yours\n", url,
		       url);
	}
	char ip[16] = "its IP address";

	(void)net_ip_str(ip, sizeof(ip));
	printf("setup page   http://%s/ or http://%s.local/ (hold the button for 3 s)\n", ip,
	       discover_hostname());
}

static int cmd_cloud(int argc, char **argv)
{
	if (argc == 1) {
		cloud_show();
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "check") == 0) {
		esp_err_t err = hello_check();

		printf("%s\n", err == ESP_OK ? "asking the cloud: the log and `cloud` show the answer"
		             : err == ESP_ERR_INVALID_STATE
		                     ? "no certificate: the gateway says hello anyway"
		                     : "the hello task did not start");
		return err == ESP_OK ? 0 : 1;
	}
	if (argc == 2 && strcmp(argv[1], "forget") == 0) {
		hello_forget();
		printf("let go: certificate, code, pin and the cloud's network are wiped; "
		       "the gateway says hello again\n");
		return 0;
	}
	if (argc == 4 && strcmp(argv[1], "pair") == 0) {
		esp_err_t err = hello_pair(argv[2], argv[3]);

		printf("%s\n", err == ESP_OK ? "asking that cloud: `cloud` shows how it goes"
		             : err == ESP_ERR_INVALID_STATE
		                     ? "added to a cloud already: `cloud forget` first"
		                     : "not a cloud's address and a pairing code");
		return err == ESP_OK ? 0 : 1;
	}
	if (argc == 3 && strcmp(argv[1], "accept") == 0) {
		esp_err_t err = hello_accept(argv[2]);

		printf("%s\n", err == ESP_OK ? "that cloud may add this gateway, for ten minutes: "
		                               "`cloud` shows how it goes"
		             : err == ESP_ERR_INVALID_STATE
		                     ? "it belongs to a cloud: `cloud forget` first"
		                     : "not a cloud's address");
		return err == ESP_OK ? 0 : 1;
	}
	printf("usage: cloud | cloud check | cloud forget | cloud pair <address> <code> | "
	       "cloud accept <address>\n");
	return 1;
}

static int cmd_info(int argc, char **argv)
{
	(void)argc; (void)argv;
	char code  [17] = {0};
	char fp    [65] = {0};
	char host  [65] = {0};
	char until [33] = {0};
	bool committed = false;
	uint16_t port = 0;

	(void)identity_get_code           (code,  sizeof(code));
	(void)identity_get_cert_fingerprint(fp,    sizeof(fp));
	(void)identity_get_broker_host    (host,  sizeof(host));
	(void)identity_get_broker_port    (&port);
	(void)config_get_str(CFG_CLOUD_CERT_VALID_UNTIL,
	                     until, sizeof(until), NULL);
	(void)config_get_bool(CFG_COMMISSIONED, &committed);

	printf("identity\n");
	printf("  key fp         %s\n", keystore_fingerprint());
	printf("  code           %s\n", code[0] ? code : "(unset)");
	printf("  enrolled       %s\n",
	       identity_is_enrolled() ? "yes" : "no");
	printf("  cert fp        %s\n", fp[0] ? fp : "(unset)");
	printf("  cert validity  %s\n", until[0] ? until : "(unset)");
	printf("  broker         %s:%u\n",
	       host[0] ? host : "(unset)", port);
	printf("  commissioned   %s\n", committed ? "yes" : "no");
	printf("  firmware       %s\n", esp_app_get_description()->version);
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

/* To see a crash's note arrive: the gateway restarts as after any crash. */
static int cmd_crash(int argc, char **argv)
{
	(void)argc; (void)argv;
	printf("crashing on purpose…\n");
	fflush(stdout);
	vTaskDelay(pdMS_TO_TICKS(100));   /* let stdout drain */
	abort();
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
		{ .command = "cloud",
		  .help    = "the gateway and its cloud: cloud | cloud check | "
		             "cloud forget | cloud pair <address> <code> | cloud accept <address>",
		  .hint    = "[check | forget | pair <address> <code> | accept <address>]",
		  .func    = cmd_cloud },
		{ .command = "info",
		  .help    = "show current identity state",
		  .func    = cmd_info },
		{ .command = "restart",
		  .help    = "soft restart the gateway",
		  .func    = cmd_restart },
		{ .command = "crash",
		  .help    = "crash on purpose (abort): the next start reports where",
		  .func    = cmd_crash },
		{ .command = "nvs-dump",
		  .help    = "print every config registry entry (secrets masked)",
		  .func    = cmd_nvs_dump },
	};
	dev_shell_register(cmds, sizeof(cmds) / sizeof(cmds[0]));
}

#endif /* CONFIG_ONRP_DEV_SHELL */
