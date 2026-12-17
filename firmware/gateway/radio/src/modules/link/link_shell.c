// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `link` shell commands (uart0 console): counters, the host's network
 * config and whether its MAC configuration came, the fleet table, and an
 * echo test against the host.
 */

#include <stdlib.h>

#include <zephyr/shell/shell.h>

#include "link.h"

static int cmd_stats(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	struct link_stats s;

	link_stats_get(&s);
	shell_print(sh, "rx frames %u (bytes %u), tx frames %u (bytes %u)",
		    s.rx_frames, s.rx_bytes, s.tx_frames, s.tx_bytes);
	shell_print(sh, "crc errors %u, rx overflows %u, uart errors %u, tx errors %u",
		    s.crc_errors, s.rx_overflows, s.uart_errors, s.tx_errors);
	shell_print(sh, "unknown %u, D dropped %u, P dropped %u, echo replies %u",
		    s.unknown, s.dropped_d, s.dropped_p, s.echo_rx);
	shell_print(sh, "network config %s, fleet entries %u",
		    s.cfg_received ? "received" : "not received",
		    (unsigned)link_fleet_count());
	return 0;
}

static bool key_set(const uint8_t *k)
{
	for (size_t i = 0; i < LINK_KEY_LEN; i++) {
		if (k[i] != 0U) {
			return true;
		}
	}
	return false;
}

static int cmd_cfg(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	struct link_net_cfg c;
	bool usable = link_net_cfg_get(&c);
	int n = link_mac_cfg_get(NULL, 0);

	/* The MAC starts with both (C2): the network and its configuration. */
	if (!link_net_cfg_received()) {
		shell_print(sh, "network (!F): none from the host yet");
	} else {
		/* Keys are shown as set / unset only. */
		shell_print(sh, "network (!F): id 0x%08x, sink Long RD ID 0x%08x, channel %u%s",
			    c.network_id, c.sink_long_rd_id, c.channel, c.channel ? "" : " (scan)");
		shell_print(sh, "  cipher key %s, integrity key %s — %s",
			    key_set(c.key_cipher) ? "set" : "unset",
			    key_set(c.key_integrity) ? "set" : "unset",
			    usable ? "usable" : "not usable");
	}
	if (n < 0) {
		shell_print(sh, "MAC configuration (!C): none from the host yet");
	} else if (n == 0) {
		shell_print(sh, "MAC configuration (!C): an empty one — the host has none");
	} else {
		shell_print(sh, "MAC configuration (!C): %d octets ('mac status': taken or not)", n);
	}
	shell_print(sh, "MAC %s", !usable ? "stays down: no usable !F"
				  : n <= 0 ? "stays down: no !C" : "could run");
	return 0;
}

static bool print_entry(const uint8_t eui64[LINK_EUI64_LEN], uint8_t hw_model,
			uint32_t long_rd_id, void *user)
{
	const struct shell *sh = user;

	shell_print(sh, "%02x%02x%02x%02x%02x%02x%02x%02x  hw %3u  long 0x%08x",
		    eui64[0], eui64[1], eui64[2], eui64[3], eui64[4], eui64[5],
		    eui64[6], eui64[7], hw_model, long_rd_id);
	return true;
}

static int cmd_fleet(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	link_fleet_foreach(print_entry, (void *)sh);
	shell_print(sh, "%u entries", (unsigned)link_fleet_count());
	return 0;
}

static int cmd_test(const struct shell *sh, size_t argc, char **argv)
{
	uint32_t n = argc > 1 ? strtoul(argv[1], NULL, 0) : 100U;
	uint16_t len = argc > 2 ? (uint16_t)strtoul(argv[2], NULL, 0) : 200U;
	uint32_t replies, ms;
	struct link_stats before, after;

	link_stats_get(&before);
	(void)link_echo_test(n, len, &replies, &ms);
	link_stats_get(&after);

	uint32_t bytes = 2U * replies * len;

	shell_print(sh, "%u/%u echoes of %u B in %u ms (%u kbit/s both ways), "
		    "crc errors +%u",
		    replies, n, len, ms, ms ? (bytes * 8U) / ms : 0U,
		    after.crc_errors - before.crc_errors);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(link_cmds,
	SHELL_CMD(stats, NULL, "Link counters", cmd_stats),
	SHELL_CMD(cfg, NULL, "What the host gave: network (!F), MAC configuration (!C)", cmd_cfg),
	SHELL_CMD(fleet, NULL, "Fleet table (EUI-64 <-> Long RD ID)", cmd_fleet),
	SHELL_CMD_ARG(test, NULL, "Echo test: link test [count=100] [len=200]",
		      cmd_test, 1, 2),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(link, &link_cmds, "Host link", NULL);
