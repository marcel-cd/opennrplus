// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port: what onrp_phy_init() needs.
 * Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_CONFIG_H_
#define ONRP_PHY_CONFIG_H_

#include <stdint.h>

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
	enum onrp_phy_profile profile;
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_CONFIG_H_ */
