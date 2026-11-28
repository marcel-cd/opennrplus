// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `radio [on|off|shutdown]` — power state of the DECT PHY, to find the
 * floor current by elimination:
 *
 *   on        PHY activated in its power profile (as after boot)
 *   off       PHY deactivated, modem on
 *   shutdown  modem library shut down: modem off, only the app core left
 *
 * Without an argument: show the state. Publishes APP_EVENT_PHY_DOWN
 * before going down and APP_EVENT_PHY_UP after `on`, so the ping-pong
 * module refuses to start while the radio is off.
 */

#include <errno.h>

#include <zephyr/shell/shell.h>

#include <onrp/phy.h>
#include <tybus/tybus.h>

#include "app.h"
#include "events.h"
#include "pingpong.h"

static void print_state(const struct shell *sh)
{
	struct onrp_phy *phy = app_phy();

	shell_print(sh, "radio %s, mode %s", onrp_phy_power_str(onrp_phy_power(phy)),
		    onrp_phy_profile_str(onrp_phy_profile(phy)));
}

static int set(const struct shell *sh, enum onrp_phy_power p)
{
	if (pingpong_role() != PINGPONG_IDLE) {
		shell_error(sh, "pp stop first");
		return -EBUSY;
	}

	struct onrp_phy *phy = app_phy();
	enum onrp_phy_power from = onrp_phy_power(phy);

	if (from == p) {
		print_state(sh);
		return 0;
	}
	if (from == ONRP_PHY_POWER_ON) {
		tyBusPublish(APP_EVENT_PHY_DOWN, NULL, 0);
	}

	int err = onrp_phy_power_set(phy, p);

	if (onrp_phy_power(phy) == ONRP_PHY_POWER_ON && from != ONRP_PHY_POWER_ON) {
		tyBusPublish(APP_EVENT_PHY_UP, NULL, 0);
	}
	if (err) {
		shell_error(sh, "failed (%d)", err);
	}
	print_state(sh);
	return err;
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	print_state(sh);
	return 0;
}

static int cmd_on(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	return set(sh, ONRP_PHY_POWER_ON);
}

static int cmd_off(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	return set(sh, ONRP_PHY_POWER_DEACTIVATED);
}

static int cmd_shutdown(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	return set(sh, ONRP_PHY_POWER_OFF);
}

SHELL_STATIC_SUBCMD_SET_CREATE(radio_cmds,
			       SHELL_CMD(on, NULL, "PHY activated in its power profile", cmd_on),
			       SHELL_CMD(off, NULL, "PHY deactivated, modem on", cmd_off),
			       SHELL_CMD(shutdown, NULL, "modem off (modem library shut down)",
					 cmd_shutdown),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(radio, &radio_cmds, "DECT PHY power state (no argument: show it)",
		   cmd_status);
