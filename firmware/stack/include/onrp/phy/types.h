// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port: the stack's time unit, frame geometry and identity
 * constants. Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_TYPES_H_
#define ONRP_PHY_TYPES_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Stack time ------------------------------------------------------- */

/* The one time unit of the whole stack (PHY port, MAC, simulator):
 * 1 tick = 1 / (40 × 1.728 MHz) = 1 / 69.12 MHz, derived from the
 * standard's grid, not from a chip. With μ = 1 (TS 103 636-3 4.3) a
 * frame is 10 ms with 24 slots of 2 subslots of 5 symbols — all whole
 * numbers of ticks. Absolute times are uint64 ticks of the backend's
 * clock (onrp_phy_time_get()); each backend converts to its own clock
 * (nrf91: the modem time already runs at this rate; sim: virtual). */
#define ONRP_PHY_TICKS_PER_MS     69120U
#define ONRP_PHY_FRAME_TICKS      691200U /* 10 ms */
#define ONRP_PHY_SLOT_TICKS       28800U  /* 416.67 µs */
#define ONRP_PHY_SUBSLOT_TICKS    14400U  /* 208.33 µs */
#define ONRP_PHY_SLOTS_PER_FRAME  24U
#define ONRP_PHY_SUBSLOTS_PER_FRAME 48U

#define ONRP_PHY_MS_TO_TICKS(ms)  ((uint64_t)(ms) * ONRP_PHY_TICKS_PER_MS)
#define ONRP_PHY_US_TO_TICKS(us)  (((uint64_t)(us) * ONRP_PHY_TICKS_PER_MS) / 1000U)
#define ONRP_PHY_TICKS_TO_US(t)   (((uint64_t)(t) * 1000U) / ONRP_PHY_TICKS_PER_MS)

/* Longest packet the PHY port sizes, in subslots (8 slots). */
#define ONRP_PHY_MAX_SUBSLOTS     16U

/* OFDM symbol (μ = 1); a subslot is 5 symbols (TS 103 636-4 6.2.1). */
#define ONRP_PHY_SYMBOL_TICKS     2880U
#define ONRP_PHY_SYMBOLS_PER_SUBSLOT 5U
/* Guard interval at the end of every packet, μ = 1: 4/9 symbol
 * (TS 103 636-3 5.1; not in the local spec set, to verify). STF + GI
 * = 2 symbols = MINIMUM_LBT_PERIOD (TS 103 636-4 7.2). */
#define ONRP_PHY_GI_TICKS         1280U
/* LBT period range. The minimum is TS 103 636-4's MINIMUM_LBT_PERIOD
 * (STF + GI); the maximum is what the nrf91 modem accepts. */
#define ONRP_PHY_LBT_PERIOD_MIN   (2U * ONRP_PHY_SYMBOL_TICKS)
#define ONRP_PHY_LBT_PERIOD_MAX   (110U * ONRP_PHY_SYMBOL_TICKS)

/* ---- Received payload -------------------------------------------------- */

/* Largest received payload copied into an event (bytes); longer ones
 * are truncated and flagged. Kconfig sets it in the firmware; plain-C
 * builds (simulator, tests) get the default. 700 = the largest
 * transport block (MCS4, 4 slots). */
#ifdef CONFIG_ONRP_PHY_RX_MAX_LEN
#define ONRP_PHY_RX_MAX_LEN       CONFIG_ONRP_PHY_RX_MAX_LEN
#else
#define ONRP_PHY_RX_MAX_LEN       256
#endif

/* ---- Identities -------------------------------------------------------- */

/* Short RD ID values (TS 103 636-4 4.2.3.3). */
#define ONRP_PHY_SHORT_ID_BROADCAST 0xFFFFU

/* Cancel every scheduled operation. */
#define ONRP_PHY_HANDLE_ALL         UINT32_MAX

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_TYPES_H_ */
