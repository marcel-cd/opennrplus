// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `radio [on|off|shutdown]` — power state of the DECT PHY, to find the
 * floor current by elimination:
 *
 *   on        PHY activated in its power profile (as after boot)
 *   off       PHY deactivated, modem on
 *   shutdown  modem library shut down: modem off, only the app core left
 *
 * Without an argument: show the state. Publishes BENCH_EVENT_PHY_DOWN
 * before going down and BENCH_EVENT_PHY_UP after `on`, so the ping-pong
 * module refuses to start while the radio is off.
 *
 *   gap [ticks …]  the frame-map guard experiment (radio_gap.c):
 *                  a TX, then an RX that many ticks after its
 *                  end; default a sweep from the reported gap down to 0
 */

#include <errno.h>
#include <stdlib.h>

#include <zephyr/shell/shell.h>

#include <onrp/phy.h>
#include <tybus/tybus.h>

#include <onrp/phy/nrf91.h>
#include "bench.h"
#include "bench_evt.h"
#include "pingpong.h"
#include "radio_gap.h"

static void print_state(const struct shell *sh)
{
	struct onrp_phy *phy = onrp_phy_nrf91();

	shell_print(sh, "radio %s, mode %s", onrp_phy_power_str(onrp_phy_power(phy)),
		    onrp_phy_profile_str(onrp_phy_profile(phy)));
}

static int set(const struct shell *sh, enum onrp_phy_power p)
{
	if (pingpong_role() != PINGPONG_IDLE || bench_node_running()) {
		shell_error(sh, "pp stop / mac stop first");
		return -EBUSY;
	}

	struct onrp_phy *phy = onrp_phy_nrf91();
	enum onrp_phy_power from = onrp_phy_power(phy);

	if (from == p) {
		print_state(sh);
		return 0;
	}
	if (from == ONRP_PHY_POWER_ON) {
		tyBusPublish(BENCH_EVENT_PHY_DOWN, NULL, 0);
	}

	int err = onrp_phy_power_set(phy, p);

	if (onrp_phy_power(phy) == ONRP_PHY_POWER_ON && from != ONRP_PHY_POWER_ON) {
		tyBusPublish(BENCH_EVENT_PHY_UP, NULL, 0);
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

static int cmd_gap(const struct shell *sh, size_t argc, char **argv)
{
	/* From the nRF9151's reported gap (26 956 ticks) down to none;
	 * 28 800 - 26 956 = 1 844 is what the 2-subslot guard leaves. */
	static const uint32_t sweep[] = {28800, 26956, 25920, 24000, 20000, 16000, 12000,
					 8000, 4000, 1844, 0};
	struct onrp_phy *phy = onrp_phy_nrf91();
	const struct onrp_phy_caps *c = onrp_phy_caps(phy);
	size_t n = argc > 1 ? argc - 1 : ARRAY_SIZE(sweep);

	if (pingpong_role() != PINGPONG_IDLE || bench_node_running()) {
		shell_error(sh, "pp stop / mac stop first");
		return -EBUSY;
	}
	if (onrp_phy_power(phy) != ONRP_PHY_POWER_ON) {
		shell_error(sh, "radio not on");
		return -EAGAIN;
	}
	shell_print(sh, "reported gap (immediate): %u ticks; TX 2 subslots, then RX after:",
		    c->timing_valid ? c->timing[ONRP_PHY_PROFILE_IMMEDIATE].gap : 0U);
	for (size_t i = 0; i < n; i++) {
		uint32_t g = argc > 1 ? (uint32_t)strtoul(argv[i + 1], NULL, 0) : sweep[i];
		uint8_t tx = 0, rx = 0;
		int err = radio_gap_measure(g, &tx, &rx);

		if (err) {
			shell_error(sh, "%6u ticks: refused (%d)", g, err);
			continue;
		}
		shell_print(sh, "%6u ticks (%4u us): TX %s, RX %s", g,
			    (unsigned int)ONRP_PHY_TICKS_TO_US(g), onrp_phy_result_str(tx),
			    onrp_phy_result_str(rx));
	}
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(radio_cmds,
			       SHELL_CMD(on, NULL, "PHY activated in its power profile", cmd_on),
			       SHELL_CMD(off, NULL, "PHY deactivated, modem on", cmd_off),
			       SHELL_CMD(shutdown, NULL, "modem off (modem library shut down)",
					 cmd_shutdown),
			       SHELL_CMD_ARG(gap, NULL, "[ticks ...] TX then RX that long after it "
					 "(frame-map guard)", cmd_gap, 1, 12),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(radio, &radio_cmds, "DECT PHY power state (no argument: show it)",
		   cmd_status);
