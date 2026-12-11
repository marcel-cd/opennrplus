// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac keys` and `mac auto` — the MAC security mode 1 keys (S1,
 * pre-shared until CoJP) and the start at boot (doc/stack/mac.org,
 * "Bench setup"):
 *
 *   mac keys <cipher> <integrity>  32 hex digits each (optional 0x), as
 *                          in the host's `!F`; taken at once and stored
 *   mac keys clear         delete them (flash and RAM)
 *   mac keys               their key check values, stored or not
 *   mac auto [on|off]      start the PT at boot with the stored keys;
 *                          without a network look for one (join_auto.h)
 *                          (default on)
 *
 * The keys are never echoed: the key check value (KCV, the first 3
 * octets of AES-128(key, 0^128) per key) is what to compare with the
 * gateway.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include "node_mac.h"
#include "node_mac_shell.h"
#include "node_mac_store.h"
#include <onrp/node_adv.h>

static const char *auto_str(void)
{
	return node_mac_store_auto() ? "on" : "off";
}

/* Without keys at boot: a join (join_auto.h), or nothing. */
#if defined(CONFIG_ONRP_NODE_JOIN) && CONFIG_ONRP_NODE_JOIN_AUTO_PAUSE_MAX_S > 0
#define NO_KEYS_AT_BOOT " (no keys: it looks for a network at boot)"
#else
#define NO_KEYS_AT_BOOT " (no keys: nothing starts at boot)"
#endif

/* 32 hex digits, an optional 0x in front (as the host's radio-net). */
static bool parse_key(const char *s, uint8_t out[16])
{
	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		s += 2;
	}
	if (strlen(s) != 32U) {
		return false;
	}
	for (int i = 0; i < 16; i++) {
		char byte[3] = {s[2 * i], s[2 * i + 1], '\0'};
		char *end;
		unsigned long v = strtoul(byte, &end, 16);

		if (end != &byte[2]) {
			return false;
		}
		out[i] = (uint8_t)v;
	}
	return true;
}

void node_mac_sh_keys_status(const struct shell *sh)
{
	char kcv[NODE_MAC_KCV_STR_LEN];

	if (!node_mac_keys_kcv(kcv)) {
		shell_print(sh, "keys none ('mac keys'); autostart %s", auto_str());
		return;
	}
	shell_print(sh, "keys KCV %s (cipher/integrity), %s; autostart %s", kcv,
		    IS_ENABLED(CONFIG_ONRP_NODE_STORE) ? "stored" : "RAM only", auto_str());
}

static int keys_set(const struct shell *sh, const char *cipher, const char *integrity)
{
	uint8_t c[16], k[16];
	char kcv[NODE_MAC_KCV_STR_LEN];
	bool parsed = parse_key(cipher, c) && parse_key(integrity, k);
	int err = parsed ? node_mac_keys_set(c, k) : -EINVAL; /* the node stores them */

	memset(c, 0, sizeof(c));
	memset(k, 0, sizeof(k));
	if (!parsed) {
		shell_error(sh, "keys: 32 hex digits each (cipher, then integrity)");
		return err;
	}
	if (err) {
		shell_error(sh, "keys refused (%d)", err);
		return err;
	}
	/* Never echo the keys: their check values only. */
	(void)node_mac_keys_kcv(kcv);
	shell_print(sh, "MAC keys set%s, KCV %s (cipher/integrity); autostart %s",
		    IS_ENABLED(CONFIG_ONRP_NODE_STORE) ? " and stored" : " (RAM only)", kcv,
		    auto_str());
	return 0;
}

static int keys_clear(const struct shell *sh)
{
	int err = node_mac_keys_clear();

	if (err == -EBUSY) {
		shell_error(sh, "the MAC runs: 'mac stop' first");
		return err;
	}
	if (err) {
		shell_error(sh, "MAC keys not deleted (%d)", err);
		return err;
	}
	shell_print(sh, "MAC keys deleted");
	return 0;
}

int node_mac_cmd_keys(const struct shell *sh, size_t argc, char **argv)
{
	if (argc == 1) {
		node_mac_sh_keys_status(sh);
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "clear") == 0) {
		return keys_clear(sh);
	}
	if (argc != 3) {
		shell_error(sh, "mac keys <cipher hex> <integrity hex> | clear");
		return -EINVAL;
	}
	return keys_set(sh, argv[1], argv[2]);
}

int node_mac_cmd_power(const struct shell *sh, size_t argc, char **argv)
{
	static const char *const names[] = {"default", "battery", "mains"};

	if (argc == 2) {
		uint8_t p = 0;

		while (p < 3U && strcmp(argv[1], names[p]) != 0) {
			p++;
		}
		if (p == 3U) {
			shell_error(sh, "mac power battery|mains|default");
			return -EINVAL;
		}

		int err = node_mac_store_power_set(p);

		if (err) {
			shell_error(sh, "not stored (%d)", err);
			return err;
		}
	}
	shell_print(sh, "power: %s (%s, from the next start: Power Const for the gateway's airtime "
		    "profile)",
		    node_mac_battery() ? "battery" : "mains", names[node_mac_store_power()]);
	return 0;
}

int node_mac_cmd_auto(const struct shell *sh, size_t argc, char **argv)
{
	if (argc == 2) {
		bool on = strcmp(argv[1], "on") == 0;

		if (!on && strcmp(argv[1], "off") != 0) {
			shell_error(sh, "mac auto on|off");
			return -EINVAL;
		}

		int err = node_mac_store_auto_set(on);

		if (err) {
			shell_error(sh, "not stored (%d)", err);
			return err;
		}
	}
	shell_print(sh, "autostart %s%s", auto_str(),
		    node_mac_have_keys() || !node_mac_store_auto() ? "" : NO_KEYS_AT_BOOT);
	return 0;
}

int node_mac_cmd_route(const struct shell *sh, size_t argc, char **argv)
{
	if (argc == 2) {
		bool on = strcmp(argv[1], "on") == 0;

		if (!on && strcmp(argv[1], "off") != 0) {
			shell_error(sh, "mac route on|off");
			return -EINVAL;
		}

		int err = !IS_ENABLED(CONFIG_ONRP_NODE_ROUTING) ? -ENOTSUP
								: node_mac_store_route_set(on);

		if (err) {
			shell_error(sh, "not stored (%d)%s", err,
				    err == -ENOTSUP ? ": a build without CONFIG_ONRP_NODE_ROUTING" : "");
			return err;
		}
		shell_print(sh, "routing %s from the next restart", on ? "on" : "off");
		return 0;
	}
	shell_print(sh, "routing %s (stored: %s)", node_mac_node()->cfg.may_route ? "on" : "off",
		    node_mac_store_route() ? "on" : "off");
	return 0;
}

int node_mac_cmd_ignore(const struct shell *sh, size_t argc, char **argv)
{
	if (argc == 2) {
		char *end = NULL;
		unsigned long id = strcmp(argv[1], "off") == 0 ? 0UL : strtoul(argv[1], &end, 16);
		int err;

		if (id > UINT32_MAX || (end != NULL && *end != '\0')) {
			shell_error(sh, "mac ignore <Long RD ID, hex>|off");
			return -EINVAL;
		}
		err = node_mac_store_ignore_set((uint32_t)id);
		if (err) {
			shell_error(sh, "not stored (%d)", err);
			return err;
		}
	}
	if (node_mac_store_ignore() == 0U) {
		shell_print(sh, "no FT ignored");
	} else {
		shell_print(sh, "FT 0x%08x ignored: never this node's parent (development)",
			    node_mac_store_ignore());
	}
	return 0;
}

/* A router's (or a test sink's) cell changes its channel (plan 4.5e). */
int node_mac_cmd_move(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long ch = argc > 1 ? strtoul(argv[1], NULL, 0) : 0UL;
	int err = onrp_node_channel_move(node_mac_node(), (uint16_t)ch);

	if (err) {
		shell_error(sh, "%s (%d)",
			    err == -EALREADY ? "a change is under way" : "no cell runs here", err);
		return err;
	}
	shell_print(sh, "the cell changes its channel (%s): announced now, see the log",
		    ch != 0UL ? "as given" : "the best other one of a scan");
	return 0;
}
