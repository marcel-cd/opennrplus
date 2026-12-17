// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY backend for the nRF91x1 with Nordic's DECT NR+ PHY modem
 * firmware (mfw-nr+-phy), CONFIG_ONRP_PHY_NRF91. Only the instance
 * getter; everything else goes through <onrp/phy.h>.
 *
 * Backend facts (the port's contract leaves them to the backend):
 *  - Events arrive in the backend's event thread
 *    (CONFIG_ONRP_PHY_NRF91_THREAD_PRIORITY), copied from the modem's
 *    interrupt; the callback may log, lock and schedule.
 *  - The HARQ responder runs in the modem library's IPC interrupt.
 *  - Power profiles map to the modem's radio modes: IMMEDIATE = low
 *    latency, STANDBY_LBT = low latency with standby, STANDBY_NO_LBT =
 *    non-LBT with standby.
 *  - onrp_phy_time_get() asks the modem (blocking control call).
 */

#ifndef ONRP_PHY_NRF91_H_
#define ONRP_PHY_NRF91_H_

#include <onrp/phy.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The one modem of the chip. */
struct onrp_phy *onrp_phy_nrf91(void);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_NRF91_H_ */
