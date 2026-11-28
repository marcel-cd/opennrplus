// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY: bring-up and configuration — init, identities, carrier.
 * Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_CONFIG_H_
#define ONRP_PHY_CONFIG_H_

#include <stdint.h>

#include <onrp/phy/events.h>
#include <onrp/phy/power.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_phy_cfg {
	/* 32-bit Network ID (TS 103 636-4 4.2.3.1). The 8 LSB go into the
	 * physical header as Short Network ID; neither part may be zero. */
	uint32_t network_id;
	/* Absolute carrier number (TS 103 636-2 5.4.2). Check your local
	 * regulations. Also selects the band group (band 4 = sub-GHz). */
	uint16_t carrier;
	enum onrp_phy_radio_mode radio_mode;
};

/* Bring the modem up: modem library, DECT PHY init, configure, read the
 * capabilities, bands and latency info, activate in cfg->radio_mode.
 * Blocking; call once from a thread. cb receives every RX / RX_ERR /
 * OP_DONE / RSSI event. */
int onrp_phy_init(const struct onrp_phy_cfg *cfg, onrp_phy_evt_cb_t cb);

/* This device's Short RD ID (never 0 or 0xFFFF). Starts as a value
 * stable per chip; the MAC sets its random one (TS 103 636-4 4.2.3.3). */
uint16_t onrp_phy_short_id(void);
int onrp_phy_short_id_set(uint16_t id);
uint32_t onrp_phy_network_id(void);
uint16_t onrp_phy_carrier(void);

/* Change the default carrier. Only within the configured band group. */
int onrp_phy_carrier_set(uint16_t carrier);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_CONFIG_H_ */
