// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port: power profiles (latency vs. idle current) and power
 * states of the radio. Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_POWER_H_
#define ONRP_PHY_POWER_H_

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Power profiles --------------------------------------------------- */

/* What the radio does between operations. The backend maps each profile
 * to its own modes (nrf91: the modem's radio modes) and states the cost
 * of each in its capabilities (lead time, gap; <onrp/phy/caps.h>). The
 * MAC requires LBT only for random access (TS 103 636-4 5.3.1), so a
 * node that sleeps between its scheduled resources runs them without it. */
enum onrp_phy_profile {
	/* Radio ready between operations: lowest latency, highest idle
	 * current. The only profile that accepts start_time = 0
	 * (immediately). LBT available. */
	ONRP_PHY_PROFILE_IMMEDIATE,
	/* Standby between operations, operations need more lead. LBT
	 * available. */
	ONRP_PHY_PROFILE_STANDBY_LBT,
	/* Standby, lowest idle current; no LBT. */
	ONRP_PHY_PROFILE_STANDBY_NO_LBT,
	ONRP_PHY_PROFILE_COUNT,
};

/* Name for logs. */
const char *onrp_phy_profile_str(enum onrp_phy_profile p);

/* ---- Power states ----------------------------------------------------- */

/* Power state of the radio, highest first. onrp_phy_init() ends in ON;
 * operations (tx, rx, rssi, time) are accepted only in ON. */
enum onrp_phy_power {
	ONRP_PHY_POWER_ON,          /* radio usable, in the current profile */
	ONRP_PHY_POWER_DEACTIVATED, /* radio off, backend initialised */
	ONRP_PHY_POWER_OFF,         /* backend shut down (nrf91: modem off) */
};

/* Name for logs. */
const char *onrp_phy_power_str(enum onrp_phy_power p);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_POWER_H_ */
