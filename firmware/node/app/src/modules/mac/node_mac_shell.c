// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac` shell commands — the MAC core on the node (doc/stack/mac.md,
 * bench tests):
 *
 *   mac keys <cipher> <integrity>  MAC security mode 1 keys, 32 hex
 *                          digits each (optional 0x), as in the host's `!F`
 *   mac pt start           search the network's beacons, sync, associate
 *   mac pt release         Association Release, then stay out
 *   mac pt assoc           associate again
 *   mac send <text>        an SDU to the FT on the allocation (4.2f); what
 *                          comes back (DL) is logged
 *   mac ft start           scan (or radio.channel), beacons, children
 *   mac ft children        the FT's children
 *   mac stop               either role
 *   mac status             state, channel, FT, SFN, drift, association
 *   mac cfg                the configuration (C2) by key
 *   mac set <key> <value>  change one key; applies at once if running
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>

#include "node_mac.h"

static int report(const struct shell *sh, int err)
{
	switch (err) {
	case 0:
		break;
	case -EBUSY:
		shell_error(sh, "ping-pong runs — pp stop first");
		break;
	case -EAGAIN:
		shell_error(sh, "radio not on ('radio on')");
		break;
	case -EALREADY:
		shell_error(sh, "already %s", node_mac_running() ? "running — mac stop first"
								  : "stopped");
		break;
	default:
		shell_error(sh, "error %d", err);
		break;
	}
	return err;
}

static int cmd_pt_start(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "PT 0x%08x: searching (log shows beacons, sync, association)",
		    node_mac_long_id());
	if (!node_mac_have_keys()) {
		shell_warn(sh, "no keys yet ('mac keys'): it syncs but does not associate");
	}
	return report(sh, node_mac_start(ONRP_MAC_ROLE_PT));
}

static int cmd_ft_start(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "FT 0x%08x: %s", node_mac_long_id(),
		    node_mac_cfg()->radio.channel ? "beacons on radio.channel" : "scan, then beacons");
	return report(sh, node_mac_start(ONRP_MAC_ROLE_FT));
}

static int cmd_stop(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	return report(sh, node_mac_stop());
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_status st;
	char text[1024];

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (node_mac_status(&st) != 0) {
		shell_error(sh, "no MAC instance");
		return -ENODEV;
	}
	(void)onrp_mac_status_format(&st, text, sizeof(text));
	shell_print(sh, "%s", text);
	return 0;
}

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

static int cmd_keys(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t c[16], k[16];

	ARG_UNUSED(argc);
	if (!parse_key(argv[1], c) || !parse_key(argv[2], k)) {
		shell_error(sh, "keys: 32 hex digits each (cipher, then integrity)");
		return -EINVAL;
	}

	int err = node_mac_keys_set(c, k);

	memset(c, 0, sizeof(c));
	memset(k, 0, sizeof(k));
	if (err) {
		return report(sh, err);
	}
	/* Never echo the keys. */
	shell_print(sh, "MAC keys set (RAM only; again after a reset)");
	return 0;
}

static int cmd_pt_release(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "Association Release by random access; no new association");
	return report(sh, node_mac_assoc_set(false));
}

static int cmd_pt_assoc(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (!node_mac_have_keys()) {
		shell_warn(sh, "no keys yet ('mac keys'): security.mode 1 needs them");
	}
	return report(sh, node_mac_assoc_set(true));
}

/* The words joined by single spaces: the SDU. */
static size_t join(size_t argc, char **argv, uint8_t *out, size_t cap)
{
	size_t n = 0;

	for (size_t i = 1; i < argc; i++) {
		size_t l = strlen(argv[i]);

		if (i > 1 && n < cap) {
			out[n++] = ' ';
		}
		l = l < cap - n ? l : cap - n;
		memcpy(&out[n], argv[i], l);
		n += l;
	}
	return n;
}

static int cmd_send(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t sdu[ONRP_MAC_SDU_MAX + 1];
	size_t max = node_mac_send_max();
	size_t n = join(argc, argv, sdu, sizeof(sdu));

	if (n > max) {
		shell_error(sh, "%u octets, at most %u at this MCS (radio.mcs)", (unsigned int)n,
			    (unsigned int)max);
		return -EMSGSIZE;
	}

	int h = node_mac_send(sdu, n);

	if (h == -EAGAIN) {
		shell_error(sh, "not associated ('mac status')");
		return h;
	}
	if (h < 0) {
		return report(sh, h);
	}
	shell_print(sh, "data %d: %u octets queued for the next UL occurrence", h, (unsigned int)n);
	return 0;
}

static int cmd_children(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_child_info c;
	char line[240];
	unsigned int i = 0;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	while (node_mac_child_get(i, &c) == 0) {
		(void)onrp_mac_child_format(&c, line, sizeof(line));
		shell_print(sh, "%u: %s", i, line);
		i++;
	}
	shell_print(sh, "%u child(ren)", i);
	return 0;
}

static int cmd_cfg(const struct shell *sh, size_t argc, char **argv)
{
	const struct onrp_mac_cfg *c = node_mac_cfg();
	const char *k;
	int32_t v;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	for (unsigned int i = 0; (k = onrp_mac_cfg_key_name(i)) != NULL; i++) {
		if (onrp_mac_cfg_key_get(c, k, &v) == 0) {
			shell_print(sh, "%-34s %d", k, (int)v);
		}
	}
	return 0;
}

static int cmd_set(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_cfg *c = node_mac_cfg();
	struct onrp_mac_cfg old = *c;
	const char *why = NULL;
	char *end;
	long v = strtol(argv[2], &end, 0);

	ARG_UNUSED(argc);
	if (*argv[2] == '\0' || *end != '\0') {
		shell_error(sh, "not a number: %s", argv[2]);
		return -EINVAL;
	}

	int err = onrp_mac_cfg_key_set(c, argv[1], (int32_t)v);

	if (err == -ENOENT) {
		shell_error(sh, "unknown key %s ('mac cfg' lists them)", argv[1]);
		return err;
	}
	if (err == 0) {
		err = node_mac_cfg_apply(&why);
	}
	if (err) {
		*c = old;
		shell_error(sh, "refused: %s", why ? why : "value out of range");
		return err;
	}
	shell_print(sh, "%s = %ld%s", argv[1], v,
		    node_mac_running() ? " (applied; radio.channel at the next start)" : "");
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(mac_pt_cmds,
			       SHELL_CMD(start, NULL, "search the network, sync, associate", cmd_pt_start),
			       SHELL_CMD(release, NULL, "Association Release, stay out", cmd_pt_release),
			       SHELL_CMD(assoc, NULL, "associate (again)", cmd_pt_assoc),
			       SHELL_CMD(stop, NULL, "stop", cmd_stop),
			       SHELL_CMD(status, NULL, "state, FT, SFN, drift, association", cmd_status),
			       SHELL_SUBCMD_SET_END);

SHELL_STATIC_SUBCMD_SET_CREATE(mac_ft_cmds,
			       SHELL_CMD(start, NULL, "scan, then send beacons", cmd_ft_start),
			       SHELL_CMD(children, NULL, "children and their allocations", cmd_children),
			       SHELL_CMD(stop, NULL, "stop", cmd_stop),
			       SHELL_CMD(status, NULL, "state, channel, beacons", cmd_status),
			       SHELL_SUBCMD_SET_END);

SHELL_STATIC_SUBCMD_SET_CREATE(mac_cmds,
			       SHELL_CMD(pt, &mac_pt_cmds, "PT role", NULL),
			       SHELL_CMD(ft, &mac_ft_cmds, "FT role (tests without a gateway)", NULL),
			       SHELL_CMD_ARG(keys, NULL, "<cipher hex> <integrity hex>: MAC keys", cmd_keys, 3, 0),
			       SHELL_CMD_ARG(send, NULL, "<text>: an SDU to the FT (PT, associated)", cmd_send, 2, 9),
			       SHELL_CMD(stop, NULL, "stop the MAC", cmd_stop),
			       SHELL_CMD(status, NULL, "MAC state and counters", cmd_status),
			       SHELL_CMD(cfg, NULL, "the configuration (C2) by key", cmd_cfg),
			       SHELL_CMD_ARG(set, NULL, "<key> <value>: change one key", cmd_set, 3, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(mac, &mac_cmds, "OpenNR+ MAC (doc/stack/mac.md)", cmd_status);
