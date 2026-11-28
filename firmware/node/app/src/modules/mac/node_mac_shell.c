// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac` shell commands — the MAC core on the node (doc/stack/mac.md,
 * bench test):
 *
 *   mac pt start           search the network's beacons, sync, track
 *   mac ft start           scan (or radio.channel), Network / Cluster Beacons
 *   mac stop               either role
 *   mac status             state, channel, FT, SFN, drift, counters
 *   mac cfg                the configuration (C2) by key
 *   mac set <key> <value>  change one key; applies at once if running
 */

#include <errno.h>
#include <stdlib.h>

#include <zephyr/shell/shell.h>

#include <onrp/mac/core.h>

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
	shell_print(sh, "PT 0x%08x: searching (log shows beacons, then sync)", node_mac_long_id());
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
	char text[320];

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
			       SHELL_CMD(start, NULL, "search the network, sync to an FT", cmd_pt_start),
			       SHELL_CMD(stop, NULL, "stop", cmd_stop),
			       SHELL_CMD(status, NULL, "state, FT, SFN, drift", cmd_status),
			       SHELL_SUBCMD_SET_END);

SHELL_STATIC_SUBCMD_SET_CREATE(mac_ft_cmds,
			       SHELL_CMD(start, NULL, "scan, then send beacons", cmd_ft_start),
			       SHELL_CMD(stop, NULL, "stop", cmd_stop),
			       SHELL_CMD(status, NULL, "state, channel, beacons", cmd_status),
			       SHELL_SUBCMD_SET_END);

SHELL_STATIC_SUBCMD_SET_CREATE(mac_cmds,
			       SHELL_CMD(pt, &mac_pt_cmds, "PT role", NULL),
			       SHELL_CMD(ft, &mac_ft_cmds, "FT role (tests without a gateway)", NULL),
			       SHELL_CMD(stop, NULL, "stop the MAC", cmd_stop),
			       SHELL_CMD(status, NULL, "MAC state and counters", cmd_status),
			       SHELL_CMD(cfg, NULL, "the configuration (C2) by key", cmd_cfg),
			       SHELL_CMD_ARG(set, NULL, "<key> <value>: change one key", cmd_set, 3, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(mac, &mac_cmds, "OpenNR+ MAC (doc/stack/mac.md)", cmd_status);
