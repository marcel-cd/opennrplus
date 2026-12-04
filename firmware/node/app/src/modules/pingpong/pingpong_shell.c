// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `pp` shell commands for the ping-pong tool. See doc/node/pingpong.org.
 * This file: the command tree and the run control (ping / pong / ft / pt
 * / stop). The groups are listed in pingpong_shell.h.
 */

#include <stdlib.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include <onrp/phy.h>

#include "node_mac.h"
#include "pingpong.h"
#include "pingpong_shell.h"

/* ---- helpers ---------------------------------------------------------------- */

bool pp_sh_parse_ul(const struct shell *sh, const char *s, unsigned long min, unsigned long max,
		    unsigned long *out)
{
	char *end;
	unsigned long v = strtoul(s, &end, 0);

	if (*s == '\0' || *end != '\0' || v < min || v > max) {
		shell_error(sh, "expected a number in %lu..%lu", min, max);
		return false;
	}
	*out = v;
	return true;
}

static int report(const struct shell *sh, int err, enum pingpong_role r)
{
	switch (err) {
	case 0:
		return 0;
	case -EAGAIN:
		shell_error(sh, "radio not on ('radio on', or see the boot log)");
		break;
	case -EBUSY:
		shell_error(sh, "already running — pp stop first");
		break;
	case -EALREADY:
		shell_error(sh, "not running");
		break;
	case -EINVAL: {
		const char *why = NULL;

		(void)pingpong_cfg_check(r, &why);
		shell_error(sh, "invalid settings: %s", why ? why : "?");
		break;
	}
	default:
		shell_error(sh, "error %d", err);
		break;
	}
	return err;
}

/* The MAC shares the radio and may have started at boot (stored keys,
 * node_mac_store.h): one of them at a time. */
static bool mac_stopped(const struct shell *sh)
{
	if (node_mac_running()) {
		shell_error(sh, "the MAC runs — mac stop first");
		return false;
	}
	return true;
}

/* ---- commands --------------------------------------------------------------- */

static int cmd_ping(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long count = 0;

	if (argc > 1 && !pp_sh_parse_ul(sh, argv[1], 0, UINT32_MAX, &count)) {
		return -EINVAL;
	}
	if (!mac_stopped(sh)) {
		return -EBUSY;
	}
	return report(sh, pingpong_start_ping(count), PINGPONG_PING);
}

static int cmd_pong(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (!mac_stopped(sh)) {
		return -EBUSY;
	}
	return report(sh, pingpong_start_pong(), PINGPONG_PONG);
}

static int cmd_ft(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (!mac_stopped(sh)) {
		return -EBUSY;
	}
	return report(sh, pingpong_start_ft(), PINGPONG_FT);
}

static int cmd_pt(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long count = 0;

	if (argc > 1 && !pp_sh_parse_ul(sh, argv[1], 0, UINT32_MAX, &count)) {
		return -EINVAL;
	}
	if (!mac_stopped(sh)) {
		return -EBUSY;
	}
	return report(sh, pingpong_start_pt(count), PINGPONG_PT);
}

static int cmd_stop(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	return report(sh, pingpong_stop(), PINGPONG_IDLE);
}

/* ---- command tree ------------------------------------------------------------ */

SHELL_STATIC_SUBCMD_SET_CREATE(
	pp_set_cmds,
	SHELL_CMD_ARG(interval, NULL, "<ms> time between pings / uplinks", pp_cmd_set_interval,
		      2, 0),
	SHELL_CMD_ARG(beacon, NULL, "<ms> ft beacon period (multiple of 10)", pp_cmd_set_beacon,
		      2, 0),
	SHELL_CMD_ARG(offset, NULL,
		      "<slots> pong / ACK delay after the ping / uplink (1 slot = 416.7 us)",
		      pp_cmd_set_offset, 2, 0),
	SHELL_CMD_ARG(guard, NULL, "<us> pinger / pt RX window margin", pp_cmd_set_guard, 2, 0),
	SHELL_CMD_ARG(lead, NULL, "<us> minimum scheduling lead", pp_cmd_set_lead, 2, 0),
	SHELL_CMD_ARG(mcs, NULL, "<0-4> modulation and coding scheme", pp_cmd_set_mcs, 2, 0),
	SHELL_CMD_ARG(power, NULL, "<dBm> TX power (rounded down to a valid step)",
		      pp_cmd_set_power, 2, 0),
	SHELL_CMD_ARG(size, NULL, "<bytes> payload size", pp_cmd_set_size, 2, 0),
	SHELL_CMD_ARG(peer, NULL, "<short id|any> ponger to address", pp_cmd_set_peer, 2, 0),
	SHELL_CMD_ARG(lbt, NULL, "<on|off> listen before pings, uplinks and beacons",
		      pp_cmd_set_lbt, 2, 0),
	SHELL_CMD_ARG(verbose, NULL, "<on|off> log every exchange", pp_cmd_set_verbose, 2, 0),
	SHELL_CMD_ARG(carrier, NULL, "<n> carrier (same band group)", pp_cmd_set_carrier, 2, 0),
	SHELL_CMD_ARG(mode, NULL,
		      "<auto|immediate|standby-lbt|standby> power profile for the next run "
		      "(auto: per role)",
		      pp_cmd_set_mode, 2, 0),
	SHELL_SUBCMD_SET_END);

SHELL_STATIC_SUBCMD_SET_CREATE(
	pp_cmds,
	SHELL_CMD_ARG(ping, NULL, "[count] start pinging (0 = until stopped)", cmd_ping, 1, 1),
	SHELL_CMD(pong, NULL, "answer pings", cmd_pong),
	SHELL_CMD(ft, NULL, "beacon mode: send beacons, answer uplinks with a time correction",
		  cmd_ft),
	SHELL_CMD_ARG(pt, NULL, "[count] beacon mode: sync to an ft, then uplinks (0 = until stopped)",
		      cmd_pt, 1, 1),
	SHELL_CMD(stop, NULL, "stop and print the summary", cmd_stop),
	SHELL_CMD_ARG(stats, NULL, "[reset] statistics", pp_cmd_stats, 1, 1),
	SHELL_CMD(info, NULL, "radio and ping-pong settings", pp_cmd_info),
	SHELL_CMD(latency, NULL, "radio capabilities and scheduling limits per profile",
		  pp_cmd_latency),
	SHELL_CMD(tbs, NULL, "payload bytes per packet length and MCS", pp_cmd_tbs),
	SHELL_CMD(set, &pp_set_cmds, "change a setting", NULL),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(pp, &pp_cmds, "DECT NR+ ping-pong", NULL);
