// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac` shell commands — the MAC core on the node (doc/stack/mac.org,
 * bench tests):
 *
 *   mac keys …, mac auto … the MAC keys and the start at boot
 *                          (node_mac_keys_shell.c)
 *   mac send …, send-len …, report  data (node_data_shell.c)
 *   mac pt start           search the network's beacons, sync, associate
 *   mac pt pledge          the same without keys: a join link without MAC
 *                          security, the CoJP endpoint only (4.3b)
 *   mac pt release         Association Release, then stay out
 *   mac pt assoc           associate again
 *   mac send <text>        the text to the backend on the application
 *                          endpoint, through DLC + CVG (4.3a; up to 256
 *                          octets, in CVG segments); what comes back (DL)
 *                          is logged
 *   mac send-len <n>       n generated octets the same way (bench)
 *   mac report [n]         an OnrpStatusReport Envelope the same way; n: padded
 *                          to n octets (a long message the backend takes)
 *   mac ft start           scan (or radio.channel), beacons, children
 *   mac ft children        the FT's children
 *   mac stop               either role
 *   mac status             state, channel, FT, SFN, drift, association;
 *                          DLC / CVG counters; keys (check values) and
 *                          autostart
 *   mac cfg                the configuration (C2) by key
 *   mac set <key> <value>  change one key; applies at once if running
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>
#include <onrp/net.h>

#include "node_data.h"
#include "node_mac.h"
#include "node_mac_shell.h"

static int report(const struct shell *sh, int err)
{
	switch (err) {
	case 0:
		break;
	case -ECANCELED:
		shell_error(sh, "refused: ping-pong runs ('pp stop') or the radio is off ('radio on')");
		break;
	case -EBUSY:
		shell_error(sh, "the MAC runs in the other role — mac stop first");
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

static int cmd_pt_pledge(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "PT 0x%08x as a pledge: no keys, join link without MAC security, "
			"only the CoJP endpoint passes ('mac send' uses it)", node_mac_long_id());
	return report(sh, node_mac_start_pledge(NULL));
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
	struct onrp_net_stats ns;
	char text[1024];

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (node_mac_status(&st) != 0) {
		shell_error(sh, "no MAC instance");
		return -ENODEV;
	}
	(void)onrp_mac_status_format(&st, text, sizeof(text));
	shell_print(sh, "%s", text);
	node_data_stats(&ns);
	(void)onrp_net_stats_format(&ns, text, sizeof(text));
	shell_print(sh, "%s", text);
	node_mac_sh_keys_status(sh);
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
			       SHELL_CMD(pledge, NULL, "start without keys, over a join link (4.3b)",
					 cmd_pt_pledge),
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
			       SHELL_CMD_ARG(keys, NULL,
					     "<cipher hex> <integrity hex> | clear: MAC keys, stored",
					     node_mac_cmd_keys, 1, 2),
			       SHELL_CMD_ARG(auto, NULL, "[on|off]: the PT at boot with the stored keys",
					     node_mac_cmd_auto, 1, 1),
			       SHELL_CMD_ARG(power, NULL,
					     "[battery|mains|default]: Power Const of the PT (4.7)",
					     node_mac_cmd_power, 1, 1),
			       SHELL_CMD_ARG(route, NULL,
					     "[on|off]: the node may route, from the next restart (4.5g)",
					     node_mac_cmd_route, 1, 1),
			       SHELL_CMD_ARG(ignore, NULL,
					     "[<Long RD ID hex>|off]: an FT never taken (development, 4.5g)",
					     node_mac_cmd_ignore, 1, 1),
			       SHELL_CMD_ARG(move, NULL,
					     "[channel]: its cell changes its channel without a break",
					     node_mac_cmd_move, 1, 1),
			       SHELL_CMD_ARG(send, NULL, "<text>: to the backend (PT, associated)",
					     node_mac_cmd_send, 2, 18),
			       SHELL_CMD_ARG(send-q1, NULL, "<text>: to the backend with QoS 1 (4.5f)",
					     node_mac_cmd_send_q1, 2, 18),
			       SHELL_CMD_ARG(send-len, NULL, "<n>: n generated octets to the backend",
					     node_mac_cmd_send_len, 2, 0),
			       SHELL_CMD(event, NULL, "as a short press of the button (bench, 4.5f)",
					 node_mac_cmd_event),
			       SHELL_CMD_ARG(report, NULL,
					     "[n]: a status report Envelope to the backend; n: padded "
					     "to n octets (bench, 4.8)",
					     node_mac_cmd_report, 1, 1),
			       SHELL_CMD(stop, NULL, "stop the MAC", cmd_stop),
			       SHELL_CMD(status, NULL, "MAC state and counters", cmd_status),
			       SHELL_CMD(cfg, NULL, "the configuration (C2) by key", cmd_cfg),
			       SHELL_CMD_ARG(set, NULL, "<key> <value>: change one key", cmd_set, 3, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(mac, &mac_cmds, "OpenNR+ MAC (doc/stack/mac.org)", cmd_status);
