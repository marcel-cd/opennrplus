// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `pp stats | info | latency | tbs`: statistics, settings and modem
 * facts. See doc/node/pingpong.md.
 */

#include <string.h>

#include <zephyr/shell/shell.h>

#include <onrp/phy.h>

#include "pingpong.h"
#include "pingpong_shell.h"

/* ---- helpers ---------------------------------------------------------------- */

static void print_q(const struct shell *sh, const char *label, int32_t sum, uint32_t n, int div,
		    const char *unit)
{
	if (n == 0) {
		shell_print(sh, "  %-14s -", label);
		return;
	}
	int32_t v = sum / (int32_t)n;
	int32_t a = v < 0 ? -v : v;

	shell_print(sh, "  %-14s %s%d.%02d %s", label, v < 0 ? "-" : "", a / div,
		    (a % div) * 100 / div, unit);
}

/* ---- commands --------------------------------------------------------------- */

int pp_cmd_stats(const struct shell *sh, size_t argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "reset")) {
		pingpong_stats_reset();
		shell_print(sh, "statistics cleared");
		return 0;
	}

	struct pingpong_stats s;

	pingpong_stats_get(&s);

	shell_print(sh, "  sent           %u", s.sent);
	shell_print(sh, "  received       %u", s.received);
	shell_print(sh, "  lost           %u", s.lost);
	shell_print(sh, "  tx errors      %u", s.tx_err);
	shell_print(sh, "  rx errors      %u", s.rx_err);
	shell_print(sh, "  late           %u", s.late);
	if (s.last_err != 0) {
		shell_print(sh, "  last error     %s (%d)", onrp_phy_err_str(s.last_err),
			    s.last_err);
	}
	bool far = s.role == PINGPONG_PING || s.role == PINGPONG_PT;

	if (s.role != PINGPONG_PONG && s.received > 0 && s.dev_min != INT32_MAX) {
		int32_t avg = (int32_t)(s.dev_sum / (int64_t)s.received);

		shell_print(sh, "  %-14s min %d / avg %d / max %d ticks (1 tick = 14.5 ns)",
			    s.role == PINGPONG_PING ? "deviation" : "correction", s.dev_min, avg,
			    s.dev_max);
	}
	if (s.role == PINGPONG_PT) {
		shell_print(sh, "  resyncs        %u", s.resyncs);
		if (s.drift_valid) {
			int32_t a = s.drift_ppb < 0 ? -s.drift_ppb : s.drift_ppb;

			shell_print(sh, "  drift          %s%d.%03d ppm (our clock vs. the FT's)",
				    s.drift_ppb < 0 ? "-" : "+", a / 1000, a % 1000);
		}
	}
	print_q(sh, "RSSI here", s.rssi_near_sum, s.received, 2, "dBm");
	print_q(sh, "SNR here", s.snr_near_sum, s.received, 4, "dB");
	if (far) {
		print_q(sh, "RSSI there", s.rssi_far_sum, s.received, 2, "dBm");
		print_q(sh, "SNR there", s.snr_far_sum, s.received, 4, "dB");
	}
	if (onrp_phy_dropped_events() > 0) {
		shell_warn(sh, "  PHY events dropped: %u", onrp_phy_dropped_events());
	}
	return 0;
}

int pp_cmd_info(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	const struct pingpong_cfg *c = pingpong_cfg();
	static const char *const roles[] = {"idle", "ping", "pong", "ft", "pt"};

	shell_print(sh, "radio");
	shell_print(sh, "  short id       0x%04x", onrp_phy_short_id());
	shell_print(sh, "  network id     0x%08x", onrp_phy_network_id());
	shell_print(sh, "  carrier        %u", onrp_phy_carrier());
	shell_print(sh, "  radio mode     %s (now)", onrp_phy_radio_mode_str(onrp_phy_radio_mode()));
	shell_print(sh, "ping-pong (%s)", roles[pingpong_role()]);
	shell_print(sh, "  interval       %u ms", c->interval_ms);
	shell_print(sh, "  beacon         %u ms", c->beacon_ms);
	shell_print(sh, "  offset         %u slots (%u us)", c->offset_slots,
		    (unsigned int)ONRP_PHY_TICKS_TO_US((uint64_t)c->offset_slots *
							 ONRP_PHY_SLOT_TICKS));
	shell_print(sh, "  guard          %u us", c->guard_us);
	shell_print(sh, "  lead           %u us (in use: %u us)", c->lead_us,
		    (unsigned int)ONRP_PHY_TICKS_TO_US(pingpong_lead_ticks()));
	shell_print(sh, "  size           %u B -> %d subslots at MCS%u", c->size,
		    onrp_phy_subslots_for(c->mcs, c->size), c->mcs);
	shell_print(sh, "  tx power       %d dBm (code %u)", onrp_phy_tx_power_dbm(c->tx_power),
		    c->tx_power);
	if (c->peer == ONRP_PHY_SHORT_ID_BROADCAST) {
		shell_print(sh, "  peer           any");
	} else {
		shell_print(sh, "  peer           0x%04x", c->peer);
	}
	shell_print(sh, "  lbt            %s", c->lbt ? "on" : "off");
	if (c->radio_mode == PINGPONG_MODE_AUTO) {
		shell_print(sh, "  mode           auto: ft/pong %s, pt/ping %s",
			    onrp_phy_radio_mode_str(pingpong_mode_for(PINGPONG_FT)),
			    onrp_phy_radio_mode_str(pingpong_mode_for(PINGPONG_PT)));
	} else {
		shell_print(sh, "  mode           %s (fixed)",
			    onrp_phy_radio_mode_str((enum onrp_phy_radio_mode)c->radio_mode));
	}
	shell_print(sh, "  verbose        %s", c->verbose ? "on" : "off");
	return 0;
}

int pp_cmd_latency(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	const struct onrp_phy_latency *l = onrp_phy_latency();

	if (!l->valid) {
		shell_error(sh, "the modem did not report latency info");
		return -ENODATA;
	}

	shell_print(sh, "modem latencies (ticks, 69.12 per us):");
	for (int m = 0; m < ONRP_PHY_MODE_COUNT; m++) {
		shell_print(sh, "  %-20s op transition %u, op startup %u, to modes %u/%u/%u",
			    onrp_phy_radio_mode_str(m), l->mode[m].op_transition,
			    l->mode[m].op_startup, l->mode[m].mode_transition[0],
			    l->mode[m].mode_transition[1], l->mode[m].mode_transition[2]);
	}
	shell_print(sh, "  rx idle->active %u, active->idle %u", l->rx_idle_to_active,
		    l->rx_active_to_idle);
	shell_print(sh, "  tx idle->active %u, active->idle %u", l->tx_idle_to_active,
		    l->tx_active_to_idle);
	shell_print(sh, "  activation %u, deactivation %u", l->activation, l->deactivation);
	return 0;
}

int pp_cmd_tbs(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_print(sh, "payload bytes per packet length (subslots), TS 103 636-3 5.3:");
	shell_print(sh, "        1    2    4    6    8   12   16");
	for (uint8_t mcs = 0; mcs <= 4; mcs++) {
		static const uint8_t lens[] = {1, 2, 4, 6, 8, 12, 16};
		char line[64];
		int pos = snprintk(line, sizeof(line), "  MCS%u", mcs);

		for (size_t i = 0; i < ARRAY_SIZE(lens); i++) {
			int b = onrp_phy_tbs_bytes(mcs, lens[i]);

			pos += snprintk(line + pos, sizeof(line) - pos, b < 0 ? "    -" : " %4d",
					b);
		}
		shell_print(sh, "%s", line);
	}
	return 0;
}
