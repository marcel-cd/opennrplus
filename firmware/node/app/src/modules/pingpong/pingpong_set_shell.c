// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `pp set …`: change a ping-pong setting (only while idle, except
 * `verbose`). See doc/node/pingpong.md.
 */

#include <stdlib.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include <onrp/phy.h>

#include "pingpong.h"
#include "pingpong_shell.h"

/* ---- helpers ---------------------------------------------------------------- */

static bool parse_onoff(const struct shell *sh, const char *s, bool *out)
{
	if (!strcmp(s, "on") || !strcmp(s, "1")) {
		*out = true;
	} else if (!strcmp(s, "off") || !strcmp(s, "0")) {
		*out = false;
	} else {
		shell_error(sh, "expected on or off");
		return false;
	}
	return true;
}

static bool require_idle(const struct shell *sh)
{
	if (pingpong_role() != PINGPONG_IDLE) {
		shell_error(sh, "stop first (pp stop)");
		return false;
	}
	return true;
}

/* ---- set ---------------------------------------------------------------------- */

int pp_cmd_set_interval(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long v;

	if (!require_idle(sh) || !pp_sh_parse_ul(sh, argv[1], 10, 3600000, &v)) {
		return -EINVAL;
	}
	pingpong_cfg()->interval_ms = v;
	return 0;
}

int pp_cmd_set_beacon(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long v;

	if (!require_idle(sh) || !pp_sh_parse_ul(sh, argv[1], 50, 32000, &v)) {
		return -EINVAL;
	}
	if (v % 10 != 0) {
		shell_error(sh, "the beacon period must be a multiple of 10 ms (one frame)");
		return -EINVAL;
	}
	pingpong_cfg()->beacon_ms = v;
	return 0;
}

int pp_cmd_set_offset(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long v;

	if (!require_idle(sh) || !pp_sh_parse_ul(sh, argv[1], 1, 2400, &v)) {
		return -EINVAL;
	}
	pingpong_cfg()->offset_slots = v;
	return 0;
}

int pp_cmd_set_guard(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long v;

	if (!require_idle(sh) || !pp_sh_parse_ul(sh, argv[1], 0, 10000, &v)) {
		return -EINVAL;
	}
	pingpong_cfg()->guard_us = v;
	return 0;
}

int pp_cmd_set_lead(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long v;

	if (!require_idle(sh) || !pp_sh_parse_ul(sh, argv[1], 0, 60000, &v)) {
		return -EINVAL;
	}
	pingpong_cfg()->lead_us = v;
	return 0;
}

int pp_cmd_set_mcs(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long v;

	if (!require_idle(sh) || !pp_sh_parse_ul(sh, argv[1], 0, 4, &v)) {
		return -EINVAL;
	}
	pingpong_cfg()->mcs = v;
	return 0;
}

int pp_cmd_set_power(const struct shell *sh, size_t argc, char **argv)
{
	char *end;
	long dbm = strtol(argv[1], &end, 0);

	if (!require_idle(sh)) {
		return -EINVAL;
	}
	if (*end != '\0' || dbm < -40 || dbm > 23) {
		shell_error(sh, "expected dBm in -40..23");
		return -EINVAL;
	}
	uint8_t code = onrp_phy_tx_power_code(dbm);

	pingpong_cfg()->tx_power = code;
	shell_print(sh, "tx power %d dBm (code %u)", onrp_phy_tx_power_dbm(code), code);
	return 0;
}

int pp_cmd_set_size(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long v;

	if (!require_idle(sh) || !pp_sh_parse_ul(sh, argv[1], 1, 700, &v)) {
		return -EINVAL;
	}
	pingpong_cfg()->size = v;
	return 0;
}

int pp_cmd_set_peer(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long v;

	if (!require_idle(sh)) {
		return -EINVAL;
	}
	if (!strcmp(argv[1], "any")) {
		pingpong_cfg()->peer = ONRP_PHY_SHORT_ID_BROADCAST;
		return 0;
	}
	if (!pp_sh_parse_ul(sh, argv[1], 1, 0xFFFE, &v)) {
		return -EINVAL;
	}
	pingpong_cfg()->peer = v;
	return 0;
}

int pp_cmd_set_lbt(const struct shell *sh, size_t argc, char **argv)
{
	bool on;

	if (!require_idle(sh) || !parse_onoff(sh, argv[1], &on)) {
		return -EINVAL;
	}
	pingpong_cfg()->lbt = on;
	return 0;
}

int pp_cmd_set_verbose(const struct shell *sh, size_t argc, char **argv)
{
	bool on;

	if (!parse_onoff(sh, argv[1], &on)) {
		return -EINVAL;
	}
	pingpong_cfg()->verbose = on;
	return 0;
}

int pp_cmd_set_carrier(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long v;

	if (!require_idle(sh) || !pp_sh_parse_ul(sh, argv[1], 1, 8191, &v)) {
		return -EINVAL;
	}
	if (onrp_phy_carrier_set(v) != 0) {
		shell_error(sh, "carrier %lu is in another band group (needs a reconfigure)", v);
		return -EINVAL;
	}
	return 0;
}

int pp_cmd_set_mode(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t m;

	if (!require_idle(sh)) {
		return -EINVAL;
	}
	if (!strcmp(argv[1], "auto")) {
		m = PINGPONG_MODE_AUTO;
	} else if (!strcmp(argv[1], "ll")) {
		m = ONRP_PHY_MODE_LOW_LATENCY;
	} else if (!strcmp(argv[1], "lls")) {
		m = ONRP_PHY_MODE_LOW_LATENCY_STANDBY;
	} else if (!strcmp(argv[1], "nolbt")) {
		m = ONRP_PHY_MODE_NON_LBT_STANDBY;
	} else {
		shell_error(sh, "expected auto, ll, lls or nolbt");
		return -EINVAL;
	}
	pingpong_cfg()->radio_mode = m;
	shell_print(sh, "radio mode %s — applied when a role starts",
		    m == PINGPONG_MODE_AUTO ? "auto (per role)" : onrp_phy_radio_mode_str(m));
	return 0;
}
