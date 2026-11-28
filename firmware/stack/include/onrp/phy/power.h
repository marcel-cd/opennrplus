// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY: radio modes (latency vs. idle current) and power states
 * of the radio. Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_POWER_H_
#define ONRP_PHY_POWER_H_

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Radio modes ---------------------------------------------------------- */

enum onrp_phy_radio_mode {
	/* Radio stays partly on between operations: fastest, highest idle
	 * current. Only mode that accepts start_time = 0 (immediate). */
	ONRP_PHY_MODE_LOW_LATENCY,
	/* Drops to standby/sleep between operations; operations must be
	 * scheduled further ahead. LBT available. */
	ONRP_PHY_MODE_LOW_LATENCY_STANDBY,
	/* Lowest idle current; only RX or TX path powered, so no LBT. */
	ONRP_PHY_MODE_NON_LBT_STANDBY,
	ONRP_PHY_MODE_COUNT,
};

enum onrp_phy_radio_mode onrp_phy_radio_mode(void);

/* Switch radio mode now. Blocking. No operations may be scheduled. */
int onrp_phy_radio_mode_set(enum onrp_phy_radio_mode mode);

/* Name for logs (no modem access). */
const char *onrp_phy_radio_mode_str(enum onrp_phy_radio_mode mode);

/* ---- Power states -------------------------------------------------------- */

/* Power state of the radio, highest first. onrp_phy_init() ends in ON;
 * operations (tx, rx, rssi, time) are accepted only in ON. */
enum onrp_phy_power {
	ONRP_PHY_POWER_ON,          /* PHY activated in the current radio mode */
	ONRP_PHY_POWER_DEACTIVATED, /* PHY initialised, radio deactivated, modem on */
	ONRP_PHY_POWER_OFF,         /* PHY deinitialised, modem library shut down */
};

/* Step to `p` through the states in between. Blocking. Going down
 * cancels every operation (each still reports OP_DONE). Coming back
 * from OFF re-initialises the modem (as at boot) and keeps the radio
 * mode, carrier, short ID, HARQ hook and timing. */
int onrp_phy_power_set(enum onrp_phy_power p);
enum onrp_phy_power onrp_phy_power(void);
const char *onrp_phy_power_str(enum onrp_phy_power p);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_POWER_H_ */
