// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * PHY helpers without modem access: TX power codes and names (radio
 * mode, power state, modem result). Kept apart from the nrf91_*.c
 * wrapper so a simulated PHY (and unit tests on native_sim) can reuse
 * them.
 */

#include <errno.h>

#include <zephyr/sys/util.h>

#include <onrp/phy.h>

/* TS 103 636-4 table 6.2.1-3a. */
static const int8_t tx_power_dbm[16] = {
	-40, -30, -20, -16, -12, -8, -4, 0, 4, 7, 10, 13, 16, 19, 21, 23,
};

int onrp_phy_tx_power_dbm(uint8_t code)
{
	return code < ARRAY_SIZE(tx_power_dbm) ? tx_power_dbm[code] : -EINVAL;
}

uint8_t onrp_phy_tx_power_code(int dbm)
{
	uint8_t code = 0;

	for (uint8_t i = 0; i < ARRAY_SIZE(tx_power_dbm); i++) {
		if (tx_power_dbm[i] <= dbm) {
			code = i;
		}
	}
	return code;
}

const char *onrp_phy_radio_mode_str(enum onrp_phy_radio_mode mode)
{
	switch (mode) {
	case ONRP_PHY_MODE_LOW_LATENCY:
		return "low-latency";
	case ONRP_PHY_MODE_LOW_LATENCY_STANDBY:
		return "low-latency+standby";
	case ONRP_PHY_MODE_NON_LBT_STANDBY:
		return "non-lbt+standby";
	default:
		return "?";
	}
}

const char *onrp_phy_power_str(enum onrp_phy_power p)
{
	switch (p) {
	case ONRP_PHY_POWER_ON:
		return "on";
	case ONRP_PHY_POWER_DEACTIVATED:
		return "off (modem on)";
	case ONRP_PHY_POWER_OFF:
		return "shutdown (modem off)";
	default:
		return "?";
	}
}

/* Values of enum nrf_modem_dect_phy_err; kept as numbers here so this
 * file doesn't depend on the modem library. Negative = errno. */
const char *onrp_phy_err_str(int err)
{
	if (err < 0) {
		/* Our own: a HARQ response the PHY layer couldn't hand over. */
		return "not-sent";
	}
	switch (err) {
	case 0x0000: return "ok";
	case 0x0001: return "lbt-channel-busy";
	case 0x0002: return "unsupported-op";
	case 0x0003: return "not-found";
	case 0x0004: return "no-memory";
	case 0x0005: return "not-allowed";
	case 0x0006: return "ok-with-harq-reset";
	case 0x1000: return "op-start-time-late";
	case 0x1001: return "lbt-start-time-late";
	case 0x1002: return "rf-start-time-late";
	case 0x1003: return "invalid-start-time";
	case 0x1004: return "op-scheduling-conflict";
	case 0x1005: return "op-timeout";
	case 0x1006: return "no-ongoing-harq-rx";
	case 0x1007: return "parameter-unavailable";
	case 0x1008: return "payload-unavailable";
	case 0x1009: return "op-canceled";
	case 0x100A: return "combined-op-failed";
	case 0x100B: return "radio-mode-conflict";
	case 0x100C: return "handle-in-use";
	case 0x6000: return "unsupported-carrier";
	case 0x6001: return "unsupported-data-size";
	case 0x6002: return "invalid-network-id";
	case 0x6003: return "invalid-phy-header";
	case 0x6004: return "invalid-duration";
	case 0x6005: return "invalid-parameter";
	case 0x6006: return "tx-power-over-max-limit";
	case 0x7000: return "modem-error";
	case 0x7001: return "modem-error-rf-state";
	case 0x7002: return "temp-high";
	case 0x7003: return "prod-lock";
	default:     return "?";
	}
}
