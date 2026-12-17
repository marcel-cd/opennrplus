// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   dev_shell_radio.c
 * @brief  Dev shell: radio link commands — DEV ONLY.
 *
 *   radio-reset              pulse the radio's nRESET
 *   radio-link               link state: versions, heartbeat, counters
 *   radio-net [set …|clear]  network config pushed to the radio as `!F`
 *   radio-supervise on|off   heartbeat supervision (off while debugging)
 */
#include "sdkconfig.h"

#if defined(CONFIG_ONRP_DEV_SHELL)

#include "dev_shell_priv.h"

#include "modules/net_config/net_config.h"
#include "modules/radio_ctrl/radio_ctrl.h"
#include "modules/slip_bridge/slip_bridge.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Pulse the nRF9151's nRESET (bring-up check of the reset line). */
static int cmd_radio_reset(int argc, char **argv)
{
	(void)argc; (void)argv;
	esp_err_t err = radio_ctrl_reset_pulse();
	printf("radio reset: %s\n", esp_err_to_name(err));
	return err == ESP_OK ? 0 : 1;
}

static void print_bad_frame(const slip_bridge_link_info_t *li)
{
	printf("last bad frame: %u B, head", (unsigned)li->bad_len);
	for (size_t i = 0; i < sizeof(li->bad_head); i++) {
		printf(" %02x", li->bad_head[i]);
	}
	printf(", tail");
	for (size_t i = 0; i < sizeof(li->bad_tail); i++) {
		printf(" %02x", li->bad_tail[i]);
	}
	printf(", crc got %04x want %04x\n", li->bad_crc_got, li->bad_crc_want);
}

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
		print_bad_frame(&li);
	}
	return 0;
}

static bool parse_hex_key(const char *s, uint8_t out[NET_CONFIG_KEY_LEN])
{
	/* Accept an optional 0x prefix, as for the IDs. */
	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		s += 2;
	}
	if (strlen(s) != 2 * NET_CONFIG_KEY_LEN) {
		return false;
	}
	for (int i = 0; i < NET_CONFIG_KEY_LEN; i++) {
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

static bool key_set(const uint8_t k[NET_CONFIG_KEY_LEN])
{
	for (int i = 0; i < NET_CONFIG_KEY_LEN; i++) {
		if (k[i] != 0) {
			return true;
		}
	}
	return false;
}

static int radio_net_set(int argc, char **argv)
{
	if (argc < 6) {
		printf("usage: radio-net set <network_id> <sink_long_rd_id> "
		       "<cipher_key 32 hex> <integrity_key 32 hex> [channel]\n");
		return 1;
	}
	net_config_net_t n = {
		.network_id = (uint32_t)strtoul(argv[2], NULL, 0),
		.sink_long_rd_id = (uint32_t)strtoul(argv[3], NULL, 0),
		.channel = argc > 6 ? (uint16_t)strtoul(argv[6], NULL, 0) : 0,
	};
	if (!parse_hex_key(argv[4], n.key_cipher) ||
	    !parse_hex_key(argv[5], n.key_integrity)) {
		printf("keys must be 32 hex characters each\n");
		return 1;
	}
	esp_err_t err = net_config_net_set(&n);
	printf("radio-net set: %s (pushed to the radio)\n", esp_err_to_name(err));
	return err == ESP_OK ? 0 : 1;
}

static int cmd_radio_net(int argc, char **argv)
{
	if (argc >= 2 && strcmp(argv[1], "clear") == 0) {
		esp_err_t err = net_config_net_set(NULL);
		printf("radio-net clear: %s\n", esp_err_to_name(err));
		return err == ESP_OK ? 0 : 1;
	}
	if (argc >= 2 && strcmp(argv[1], "set") == 0) {
		return radio_net_set(argc, argv);
	}

	net_config_net_t n;
	if (!net_config_net_get(&n)) {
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

void dev_shell_radio_register(void)
{
	static const esp_console_cmd_t cmds[] = {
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
	dev_shell_register(cmds, sizeof(cmds) / sizeof(cmds[0]));
}

#endif /* CONFIG_ONRP_DEV_SHELL */
