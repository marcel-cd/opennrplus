// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac` shell commands on the gateway radio (uart0 console):
 *
 *   mac status             state, channel, next beacon, counters, children
 *   mac children           the children: IDs, class, allocation, last seen
 *   mac release <long_id>  release a child (Association Release, 5.8.6)
 *   mac cfg                the MAC configuration (C2) by key
 *   mac set <key> <value>  change one key; applies at once (C2). The
 *                          channel comes from `!F` (radio.channel is
 *                          replaced at the next start).
 */

#include <errno.h>
#include <stdlib.h>

#include <zephyr/shell/shell.h>

#include <onrp/mac/core.h>

#include "gw_mac.h"

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_status st;
	char text[640];

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (!gw_mac_running()) {
		shell_print(sh, "MAC down (no complete `!F` yet — 'link cfg')");
	}
	if (gw_mac_status(&st) != 0) {
		return -ENODEV;
	}
	(void)onrp_mac_status_format(&st, text, sizeof(text));
	shell_print(sh, "%s", text);
	return 0;
}

static int cmd_children(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_child_info c;
	char line[240];
	unsigned int i = 0;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	while (gw_mac_child_get(i, &c) == 0) {
		(void)onrp_mac_child_format(&c, line, sizeof(line));
		shell_print(sh, "%u: %s", i, line);
		i++;
	}
	shell_print(sh, "%u child(ren)", i);
	return 0;
}

static int cmd_release(const struct shell *sh, size_t argc, char **argv)
{
	char *end;
	unsigned long id = strtoul(argv[1], &end, 0);

	ARG_UNUSED(argc);
	if (*argv[1] == '\0' || *end != '\0') {
		shell_error(sh, "not a Long RD ID: %s", argv[1]);
		return -EINVAL;
	}

	int err = gw_mac_release((uint32_t)id);

	if (err) {
		shell_error(sh, "%s", err == -ENOENT ? "no such child" : "MAC down");
		return err;
	}
	shell_print(sh, "release of 0x%08lx goes into its next listen occurrence", id);
	return 0;
}

static int cmd_cfg(const struct shell *sh, size_t argc, char **argv)
{
	const struct onrp_mac_cfg *c = gw_mac_cfg();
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
	struct onrp_mac_cfg *c = gw_mac_cfg();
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
		err = gw_mac_cfg_apply(&why);
	}
	if (err) {
		*c = old;
		shell_error(sh, "refused: %s", why ? why : "value out of range");
		return err;
	}
	shell_print(sh, "%s = %ld", argv[1], v);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(mac_cmds,
			       SHELL_CMD(status, NULL, "FT state, channel, counters", cmd_status),
			       SHELL_CMD(children, NULL, "children and their allocations", cmd_children),
			       SHELL_CMD_ARG(release, NULL, "<long_id>: release a child", cmd_release, 2, 0),
			       SHELL_CMD(cfg, NULL, "the configuration (C2) by key", cmd_cfg),
			       SHELL_CMD_ARG(set, NULL, "<key> <value>: change one key", cmd_set, 3, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(mac, &mac_cmds, "OpenNR+ MAC FT (doc/stack/mac.md)", cmd_status);
