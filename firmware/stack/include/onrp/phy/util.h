// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY: helpers without modem access — transport block sizes, TX
 * power codes, result names. Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_UTIL_H_
#define ONRP_PHY_UTIL_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Payload bytes in a packet of `subslots` subslots at `mcs`
 * (transport block size, TS 103 636-3 5.3). Negative if unsupported. */
int onrp_phy_tbs_bytes(uint8_t mcs, uint8_t subslots);

/* Smallest packet length in subslots that carries `len` bytes at `mcs`.
 * Negative if it doesn't fit in ONRP_PHY_MAX_SUBSLOTS. */
int onrp_phy_subslots_for(uint8_t mcs, size_t len);

/* TX power code <-> dBm (TS 103 636-4 table 6.2.1-3a). */
int onrp_phy_tx_power_dbm(uint8_t code);
/* Highest code whose power is <= dbm (0 if below -40 dBm). */
uint8_t onrp_phy_tx_power_code(int dbm);

/* Name of a modem result (ONRP_PHY_EVT_OP_DONE's err), "not-sent" for
 * a negative errno. */
const char *onrp_phy_err_str(int err);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_UTIL_H_ */
