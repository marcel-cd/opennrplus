// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `pp stats | info | latency | tbs`: statistics, settings and radio
 * facts. See doc/node/pingpong.org.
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
		shell_print(sh, "  last error     %s (%d)",
			    s.last_err > 0 ? onrp_phy_result_str(s.last_err) : "errno", s.last_err);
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
	uint32_t dropped = onrp_phy_dropped_events(pingpong_phy());

	if (dropped > 0) {
		shell_warn(sh, "  PHY events dropped: %u", dropped);
	}
	return 0;
}

int pp_cmd_info(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	const struct pingpong_cfg *c = pingpong_cfg();
	struct onrp_phy *phy = pingpong_phy();
	static const char *const roles[] = {"idle", "ping", "pong", "ft", "pt"};

	shell_print(sh, "radio");
	shell_print(sh, "  short id       0x%04x", onrp_phy_short_id(phy));
	shell_print(sh, "  network id     0x%08x", onrp_phy_network_id(phy));
	shell_print(sh, "  carrier        %u", onrp_phy_carrier(phy));
	shell_print(sh, "  profile        %s (now)", onrp_phy_profile_str(onrp_phy_profile(phy)));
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
	if (c->profile == PINGPONG_PROFILE_AUTO) {
		shell_print(sh, "  mode           auto: ft/pong %s, pt/ping %s",
			    onrp_phy_profile_str(pingpong_profile_for(PINGPONG_FT)),
			    onrp_phy_profile_str(pingpong_profile_for(PINGPONG_PT)));
	} else {
		shell_print(sh, "  mode           %s (fixed)",
			    onrp_phy_profile_str((enum onrp_phy_profile)c->profile));
	}
	shell_print(sh, "  verbose        %s", c->verbose ? "on" : "off");
	return 0;
}

int pp_cmd_latency(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	const struct onrp_phy_caps *k = onrp_phy_caps(pingpong_phy());

	if (!k->valid) {
		shell_warn(sh, "the radio did not report its capabilities");
	}
	shell_print(sh, "capabilities: release %u, mu %u beta %u, RX MCS <= %u, %u stream(s)",
		    k->release, k->mu, k->beta, k->mcs_max, k->spatial_streams);
	shell_print(sh, "  HARQ: %u processes, soft buffer %u B, D = %u subslots, "
		    "responder budget %u us",
		    k->harq_processes, k->harq_soft_buf, k->harq_delay,
		    (unsigned int)ONRP_PHY_TICKS_TO_US(k->harq_budget));
	for (int i = 0; i < k->band_count; i++) {
		const struct onrp_phy_band *b = &k->band[i];

		shell_print(sh, "  band %u (group %u): carriers %u..%u, power class %u, "
			    "max %d dBm, RX gain %d dB",
			    b->number, b->group, b->carrier_min, b->carrier_max, b->power_class,
			    b->tx_power_max_dbm, b->rx_gain_db);
	}
	if (!k->timing_valid) {
		shell_error(sh, "the radio did not report its timing");
		return -ENODATA;
	}
	shell_print(sh, "scheduling limits (ticks, 69.12 per us): lead TX / RX / RSSI, gap");
	for (int p = 0; p < ONRP_PHY_PROFILE_COUNT; p++) {
		const struct onrp_phy_timing *t = &k->timing[p];

		shell_print(sh, "  %-15s %6u / %6u / %6u, %6u", onrp_phy_profile_str(p),
			    t->lead[ONRP_PHY_OP_TX], t->lead[ONRP_PHY_OP_RX],
			    t->lead[ONRP_PHY_OP_RSSI], t->gap);
	}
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
