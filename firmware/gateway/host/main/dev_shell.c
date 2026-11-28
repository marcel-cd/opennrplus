// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   dev_shell.c
 * @brief  esp_console-based dev shell — DEV ONLY.
 *
 * If CONFIG_ONRP_DEV_SHELL is not set, this file compiles to a
 * single no-op init function. The compile-time #error catches anyone
 * who tries to enable ONRP_DEV_SHELL alongside ONRP_GW_RELEASE.
 *
 * Commands (all gated to dev builds):
 *   enrol <serial> <token>   spawn worker, run gateway_enrol(...)
 *   info                     dump identity state (serial, fp, broker, …)
 *   reset-enrol              wipe cert + chain + key so next boot re-enrols
 *   restart                  esp_restart() with 100 ms grace for log flush
 *   nvs-dump                 print every config registry entry (secrets masked)
 *   ping <addr> [count]      ICMP ping
 *   radio-reset              pulse the radio's nRESET
 *   radio-link               link state: versions, heartbeat, counters
 *   radio-net [set …|clear]  network config pushed to the radio as `!F`
 *   radio-supervise on|off   heartbeat supervision (off while debugging)
 *
 * Transport: UART0 (the board's CH340, /dev/ttyUSB*).
 */
#include "dev_shell.h"

#include "sdkconfig.h"

#if defined(CONFIG_ONRP_DEV_SHELL)

#  if !defined(CONFIG_ONRP_GW_DEV)
#    error "CONFIG_ONRP_DEV_SHELL is incompatible with non-dev builds"
#  endif

#include "cloud/enrol.h"
#include "cloud/identity.h"
#include "config/config.h"
#include "esp_console.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"
#include "modules/fleet_push/fleet_push.h"
#include "modules/radio_ctrl/radio_ctrl.h"
#include "modules/slip_bridge/slip_bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "dev_shell";

/* ---- enrol ---------------------------------------------------------- */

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

/* ---- info ---------------------------------------------------------- */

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

/* ---- reset-enrol --------------------------------------------------- */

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

/* ---- restart ------------------------------------------------------- */

static int cmd_restart(int argc, char **argv)
{
	(void)argc; (void)argv;
	printf("restarting…\n");
	fflush(stdout);
	vTaskDelay(pdMS_TO_TICKS(100));   /* let stdout drain */
	esp_restart();
	return 0;
}

/* ---- nvs-dump ------------------------------------------------------ */

static int cmd_nvs_dump(int argc, char **argv)
{
	(void)argc; (void)argv;
	config_dump();
	return 0;
}

/* ---- ping ---------------------------------------------------------- */

static void ping_on_success(esp_ping_handle_t hdl, void *args)
{
	(void)args;
	uint32_t seqno   = 0;
	uint32_t bytes   = 0;
	uint32_t elapsed = 0;
	uint8_t  ttl     = 0;
	ip_addr_t target = {0};
	esp_ping_get_profile(hdl, ESP_PING_PROF_SEQNO,   &seqno,   sizeof(seqno));
	esp_ping_get_profile(hdl, ESP_PING_PROF_SIZE,    &bytes,   sizeof(bytes));
	esp_ping_get_profile(hdl, ESP_PING_PROF_TIMEGAP, &elapsed, sizeof(elapsed));
	esp_ping_get_profile(hdl, ESP_PING_PROF_TTL,     &ttl,     sizeof(ttl));
	esp_ping_get_profile(hdl, ESP_PING_PROF_IPADDR,  &target,  sizeof(target));
	char buf[48];
	ipaddr_ntoa_r(&target, buf, sizeof(buf));
	printf("  %u bytes from %s icmp_seq=%u ttl=%u time=%u ms\n",
	       (unsigned)bytes, buf, (unsigned)seqno, (unsigned)ttl,
	       (unsigned)elapsed);
}

static void ping_on_timeout(esp_ping_handle_t hdl, void *args)
{
	(void)args;
	uint32_t seqno   = 0;
	ip_addr_t target = {0};
	esp_ping_get_profile(hdl, ESP_PING_PROF_SEQNO,  &seqno,  sizeof(seqno));
	esp_ping_get_profile(hdl, ESP_PING_PROF_IPADDR, &target, sizeof(target));
	char buf[48];
	ipaddr_ntoa_r(&target, buf, sizeof(buf));
	printf("  request timeout for icmp_seq=%u (target %s)\n",
	       (unsigned)seqno, buf);
}

static void ping_on_end(esp_ping_handle_t hdl, void *args)
{
	(void)args;
	uint32_t requested = 0;
	uint32_t received  = 0;
	uint32_t duration  = 0;
	esp_ping_get_profile(hdl, ESP_PING_PROF_REQUEST,  &requested, sizeof(requested));
	esp_ping_get_profile(hdl, ESP_PING_PROF_REPLY,    &received,  sizeof(received));
	esp_ping_get_profile(hdl, ESP_PING_PROF_DURATION, &duration,  sizeof(duration));
	printf("--- ping statistics ---\n");
	printf("  %u packets transmitted, %u received, %u%% packet loss, time %u ms\n",
	       (unsigned)requested, (unsigned)received,
	       (requested == 0) ? 0u
	                        : (unsigned)((requested - received) * 100u / requested),
	       (unsigned)duration);
	esp_ping_stop(hdl);
	esp_ping_delete_session(hdl);
}

static int cmd_ping(int argc, char **argv)
{
	if (argc < 2) {
		printf("usage: ping <ipv4-or-ipv6-address> [count] [interval_ms] [timeout_ms]\n");
		return 1;
	}
	ip_addr_t target = {0};
	if (!ipaddr_aton(argv[1], &target)) {
		printf("bad address: %s\n", argv[1]);
		return 1;
	}

	/* Defaults: 4 pings, 5 s interval, 4 s timeout. The 5 s interval
	 * is wider than the 1 s default — esp_ping_sock matches replies
	 * only against the *most recently sent* seqno (ping_sock.c:138)
	 * so the next send must not race ahead of an in-flight reply.
	 * Our SLIP round-trip is ~1.5–2 s when the Contiki worker is busy
	 * with TSCH slots; a 1 s interval reliably loses the match. */
	esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
	cfg.target_addr = target;
	cfg.count       = (argc >= 3) ? (uint32_t)strtoul(argv[2], NULL, 10) : 4u;
	cfg.interval_ms = (argc >= 4) ? (uint32_t)strtoul(argv[3], NULL, 10) : 5000u;
	cfg.timeout_ms  = (argc >= 5) ? (uint32_t)strtoul(argv[4], NULL, 10) : 4000u;
	cfg.data_size   = 32;
	/* Default esp_ping task prio is 2 — easily starved when esp_log /
	 * USB-JTAG / tcpip thread are scheduling-heavy. Bump above the
	 * common system tasks so recvfrom drains the raw socket queue
	 * promptly and seqno matching has a chance to succeed. */
	cfg.task_prio = 8;

	esp_ping_callbacks_t cbs = {
		.on_ping_success = ping_on_success,
		.on_ping_timeout = ping_on_timeout,
		.on_ping_end     = ping_on_end,
	};

	esp_ping_handle_t hdl = NULL;
	esp_err_t err = esp_ping_new_session(&cfg, &cbs, &hdl);
	if (err != ESP_OK) {
		printf("esp_ping_new_session: %s\n", esp_err_to_name(err));
		return 1;
	}
	err = esp_ping_start(hdl);
	if (err != ESP_OK) {
		printf("esp_ping_start: %s\n", esp_err_to_name(err));
		esp_ping_delete_session(hdl);
		return 1;
	}
	printf("ping %s (%u packets)…\n",
	       argv[1], (unsigned)cfg.count);
	return 0;
}

/* ---- radio-reset -------------------------------------------------- */

/* Pulse the nRF9151's nRESET (bring-up check of the reset line). */
static int cmd_radio_reset(int argc, char **argv)
{
	(void)argc; (void)argv;
	esp_err_t err = radio_ctrl_reset_pulse();
	printf("radio reset: %s\n", esp_err_to_name(err));
	return err == ESP_OK ? 0 : 1;
}

/* ---- radio-link ---------------------------------------------------- */

static int cmd_radio_link(int argc, char **argv)
{
	(void)argc; (void)argv;
	slip_bridge_link_info_t li;
	static const char *const states[] = { "PHY down", "PHY up", "MAC running" };

	slip_bridge_link_info(&li);
	printf("link %s; radio link v%u (ours v%u)%s\n",
	       li.link_alive ? "alive" : "silent", (unsigned)li.link_version,
	       (unsigned)SLIP_LINK_VERSION,
	       li.version_known ? "" : " — no !V yet");
	if (li.version_known) {
		printf("radio firmware %s, modem %s\n", li.radio_fw,
		       li.modem_fw[0] ? li.modem_fw : "(unknown)");
	}
	if (li.hb_seen) {
		printf("heartbeat %u ms ago: up %us, %s, children %u, "
		       "radio rx %u tx %u frames, radio crc errors %u\n",
		       (unsigned)li.hb_age_ms, (unsigned)li.radio_uptime_s,
		       li.radio_state < 3 ? states[li.radio_state] : "?",
		       (unsigned)li.radio_children, (unsigned)li.radio_rx_frames,
		       (unsigned)li.radio_tx_frames, (unsigned)li.radio_crc_errors);
	} else {
		printf("no heartbeat yet\n");
	}
	printf("host: rx frames %u, crc errors %u, radio resets %u, "
	       "echo replies %u\n",
	       (unsigned)li.rx_frames_total, (unsigned)li.crc_errors,
	       (unsigned)li.radio_resets, (unsigned)li.echo_replies);
	if (li.bad_len > 0) {
		printf("last bad frame: %u B, head", (unsigned)li.bad_len);
		for (size_t i = 0; i < sizeof(li.bad_head); i++) {
			printf(" %02x", li.bad_head[i]);
		}
		printf(", tail");
		for (size_t i = 0; i < sizeof(li.bad_tail); i++) {
			printf(" %02x", li.bad_tail[i]);
		}
		printf(", crc got %04x want %04x\n", li.bad_crc_got, li.bad_crc_want);
	}
	return 0;
}

/* ---- radio-net ------------------------------------------------------- */

static bool parse_hex_key(const char *s, uint8_t out[FLEET_PUSH_KEY_LEN])
{
	if (strlen(s) != 2 * FLEET_PUSH_KEY_LEN) {
		return false;
	}
	for (int i = 0; i < FLEET_PUSH_KEY_LEN; i++) {
		char byte[3] = { s[2 * i], s[2 * i + 1], '\0' };
		char *end = NULL;
		unsigned long v = strtoul(byte, &end, 16);
		if (end != &byte[2]) {
			return false;
		}
		out[i] = (uint8_t)v;
	}
	return true;
}

static bool key_set(const uint8_t k[FLEET_PUSH_KEY_LEN])
{
	for (int i = 0; i < FLEET_PUSH_KEY_LEN; i++) {
		if (k[i] != 0) {
			return true;
		}
	}
	return false;
}

static int cmd_radio_net(int argc, char **argv)
{
	if (argc >= 2 && strcmp(argv[1], "clear") == 0) {
		esp_err_t err = fleet_push_net_set(NULL);
		printf("radio-net clear: %s\n", esp_err_to_name(err));
		return err == ESP_OK ? 0 : 1;
	}
	if (argc >= 2 && strcmp(argv[1], "set") == 0) {
		if (argc < 6) {
			printf("usage: radio-net set <network_id> <sink_long_rd_id> "
			       "<cipher_key 32 hex> <integrity_key 32 hex> [channel]\n");
			return 1;
		}
		fleet_push_net_t n = {
			.network_id = (uint32_t)strtoul(argv[2], NULL, 0),
			.sink_long_rd_id = (uint32_t)strtoul(argv[3], NULL, 0),
			.channel = argc > 6 ? (uint16_t)strtoul(argv[6], NULL, 0) : 0,
		};
		if (!parse_hex_key(argv[4], n.key_cipher) ||
		    !parse_hex_key(argv[5], n.key_integrity)) {
			printf("keys must be 32 hex characters each\n");
			return 1;
		}
		esp_err_t err = fleet_push_net_set(&n);
		printf("radio-net set: %s (pushed to the radio)\n",
		       esp_err_to_name(err));
		return err == ESP_OK ? 0 : 1;
	}

	fleet_push_net_t n;
	if (!fleet_push_net_get(&n)) {
		printf("no network config stored — the radio gets an all-zero !F\n");
		return 0;
	}
	/* Keys only as set / unset. */
	printf("network id 0x%08x, sink Long RD ID 0x%08x, channel %u%s, "
	       "cipher key %s, integrity key %s\n",
	       (unsigned)n.network_id, (unsigned)n.sink_long_rd_id,
	       (unsigned)n.channel, n.channel ? "" : " (scan)",
	       key_set(n.key_cipher) ? "set" : "unset",
	       key_set(n.key_integrity) ? "set" : "unset");
	return 0;
}

/* ---- radio-supervise ------------------------------------------------- */

static int cmd_radio_supervise(int argc, char **argv)
{
	if (argc != 2 || (strcmp(argv[1], "on") != 0 && strcmp(argv[1], "off") != 0)) {
		printf("usage: radio-supervise on|off\n");
		return 1;
	}
	bool on = strcmp(argv[1], "on") == 0;
	slip_bridge_supervision_enable(on);
	printf("radio supervision %s\n", on ? "on" : "off (no resets on missed heartbeats)");
	return 0;
}

/* ---- init ---------------------------------------------------------- */

esp_err_t dev_shell_init(void)
{
	ESP_LOGW(TAG,
	         "DEV SHELL ENABLED — "
	         "UART transport (/dev/ttyUSB*)"
	         );

	esp_console_repl_t *repl = NULL;
	esp_console_repl_config_t repl_cfg = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
	repl_cfg.prompt = "gateway> ";

	esp_console_dev_uart_config_t hw_cfg =
		ESP_CONSOLE_DEV_UART_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_console_new_repl_uart(
		&hw_cfg, &repl_cfg, &repl));

	const esp_console_cmd_t cmds[] = {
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
		{ .command = "ping",
		  .help    = "ping <ipv4-or-ipv6-addr> [count]  (default count=4)",
		  .hint    = "<address> [count]",
		  .func    = cmd_ping },
		{ .command = "radio-reset",
		  .help    = "pulse the radio's nRESET",
		  .func    = cmd_radio_reset },
		{ .command = "radio-link",
		  .help    = "host <-> radio link: versions, heartbeat, counters",
		  .func    = cmd_radio_link },
		{ .command = "radio-net",
		  .help    = "radio-net | radio-net set <network_id> <sink_long_rd_id> "
		             "<cipher_key_hex> <integrity_key_hex> [channel] | radio-net clear",
		  .hint    = "[set ...|clear]",
		  .func    = cmd_radio_net },
		{ .command = "radio-supervise",
		  .help    = "radio-supervise on|off — reset the radio on missed heartbeats",
		  .hint    = "on|off",
		  .func    = cmd_radio_supervise },
	};
	for (size_t i = 0; i < sizeof(cmds) / sizeof(cmds[0]); i++) {
		ESP_ERROR_CHECK(esp_console_cmd_register(&cmds[i]));
	}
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
