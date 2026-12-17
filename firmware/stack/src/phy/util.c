// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * PHY port helpers without radio access: TX power codes and the names
 * of profiles, power states and results. Plain C: every backend and the
 * simulator use them.
 */

#include <errno.h>

#include <onrp/phy.h>
#include <onrp/util.h>

/* TS 103 636-4 table 6.2.1-3a. */
static const int8_t tx_power_dbm[16] = {
	-40, -30, -20, -16, -12, -8, -4, 0, 4, 7, 10, 13, 16, 19, 21, 23,
};

int onrp_phy_tx_power_dbm(uint8_t code)
{
	return code < ONRP_ARRAY_SIZE(tx_power_dbm) ? tx_power_dbm[code] : -EINVAL;
}

uint8_t onrp_phy_tx_power_code(int dbm)
{
	uint8_t code = 0;

	for (uint8_t i = 0; i < ONRP_ARRAY_SIZE(tx_power_dbm); i++) {
		if (tx_power_dbm[i] <= dbm) {
			code = i;
		}
	}
	return code;
}

const char *onrp_phy_profile_str(enum onrp_phy_profile p)
{
	switch (p) {
	case ONRP_PHY_PROFILE_IMMEDIATE:
		return "immediate";
	case ONRP_PHY_PROFILE_STANDBY_LBT:
		return "standby+lbt";
	case ONRP_PHY_PROFILE_STANDBY_NO_LBT:
		return "standby-no-lbt";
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

const char *onrp_phy_result_str(int result)
{
	static const char *const names[ONRP_PHY_RESULT_COUNT] = {
		[ONRP_PHY_OK] = "ok",
		[ONRP_PHY_OK_HARQ_RESET] = "ok-with-harq-reset",
		[ONRP_PHY_ERR_LBT_BUSY] = "lbt-busy",
		[ONRP_PHY_ERR_LATE] = "late",
		[ONRP_PHY_ERR_BUSY] = "busy",
		[ONRP_PHY_ERR_CONFLICT] = "conflict",
		[ONRP_PHY_ERR_CANCELED] = "canceled",
		[ONRP_PHY_ERR_NOT_SENT] = "not-sent",
		[ONRP_PHY_ERR_INVALID] = "invalid",
		[ONRP_PHY_ERR_TX_POWER] = "tx-power-over-max",
		[ONRP_PHY_ERR_NOT_ALLOWED] = "not-allowed",
		[ONRP_PHY_ERR_NO_MEMORY] = "no-memory",
		[ONRP_PHY_ERR_RADIO] = "radio-error",
	};

	return (result >= 0 && result < ONRP_PHY_RESULT_COUNT) ? names[result] : "?";
}
