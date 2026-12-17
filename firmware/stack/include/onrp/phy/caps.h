// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port: what a radio can do, in the standard's terms — what
 * the MAC puts into its RD Capability IE (TS 103 636-4 6.4.3.5) and
 * plans its timing with. Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_CAPS_H_
#define ONRP_PHY_CAPS_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/phy/power.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Operation types, for the per-type lead time. */
enum onrp_phy_op {
	ONRP_PHY_OP_TX,
	ONRP_PHY_OP_RX,
	ONRP_PHY_OP_RSSI,
	ONRP_PHY_OP_COUNT,
};

/* Scheduling limits of one power profile, in ticks. */
struct onrp_phy_timing {
	/* Minimum time from "now" (onrp_phy_time_get()) to an operation's
	 * start_time; an operation scheduled closer fails as LATE. With
	 * LBT the TX lead counts from start_time - lbt_period. */
	uint32_t lead[ONRP_PHY_OP_COUNT];
	/* Minimum gap between the end of one operation and the start of
	 * the next. */
	uint32_t gap;
};

#define ONRP_PHY_CAPS_BANDS 4

struct onrp_phy_band {
	uint8_t group;            /* 0 = ~1.9 GHz, 1 = sub-GHz (TS 103 636-2 5.4.2) */
	uint8_t number;           /* band number (TS 103 636-2) */
	uint16_t carrier_min;     /* absolute carrier numbers (TS 103 636-2 5.4.2) */
	uint16_t carrier_max;
	uint8_t power_class;      /* RD power class (TS 103 636-2), as the radio reports it */
	int8_t tx_power_max_dbm;  /* highest TX power the radio sends in this band */
	int8_t rx_gain_db;        /* receiver sensitivity capability (RD Capability "RX gain") */
};

struct onrp_phy_caps {
	uint8_t release;          /* DECT NR+ release / version the radio implements */
	uint8_t mu;               /* subcarrier scaling factor, as the radio reports it */
	uint8_t beta;             /* Fourier transform scaling factor, ditto */
	uint8_t mcs_max;          /* highest MCS for RX */
	uint8_t spatial_streams;  /* RX spatial streams */
	uint8_t harq_processes;   /* HARQ processes (TS 103 636-4 5.5) */
	/* HARQ processing time D in subslots: feedback goes at subslot
	 * n + D + 1 (TS 103 636-4 5.5.1); the MAC signals it as "HARQ
	 * feedback delay" (6.4.3.5). */
	uint8_t harq_delay;
	uint32_t harq_soft_buf;   /* HARQ soft buffer, bytes */
	uint8_t band_count;       /* entries in band[] */
	struct onrp_phy_band band[ONRP_PHY_CAPS_BANDS];
	/* Scheduling limits per power profile; all 0 if !timing_valid. */
	struct onrp_phy_timing timing[ONRP_PHY_PROFILE_COUNT];
	/* Longest time the HARQ responder may take, ticks (<onrp/phy/harq.h>). */
	uint32_t harq_budget;
	bool valid;               /* the radio reported its capabilities */
	bool timing_valid;        /* the radio reported its timing */
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_CAPS_H_ */
