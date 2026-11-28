// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY: what the modem reports about itself — latency info and
 * capabilities (read at init / every power-up from OFF).
 * Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_CAPS_H_
#define ONRP_PHY_CAPS_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/phy/power.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Latency info (reported by the modem) ------------------------------------ */

/* All values in modem ticks. */
struct onrp_phy_latency {
	struct {
		/* Minimum gap between two scheduled operations. */
		uint32_t op_transition;
		/* Extra lead for a scheduled operation (wake-up from sleep). */
		uint32_t op_startup;
		/* Time to switch to each other radio mode. */
		uint32_t mode_transition[ONRP_PHY_MODE_COUNT];
	} mode[ONRP_PHY_MODE_COUNT];
	uint32_t rx_idle_to_active;
	uint32_t rx_active_to_idle;
	uint32_t rx_rssi_active_to_idle;  /* RX with RSSI measurement */
	uint32_t rssi_active_to_idle;     /* RSSI operation */
	uint32_t tx_idle_to_active;
	uint32_t tx_active_to_idle;
	uint32_t activation;
	uint32_t deactivation;
	bool valid;
};

/* ---- Capabilities (reported by the modem) ------------------------------------ */

#define ONRP_PHY_CAPS_VARIANTS 2
#define ONRP_PHY_CAPS_BANDS    4

/* What the modem reports; the MAC puts it into its RD Capability IE
 * (TS 103 636-4 6.4.3.5) and sizes its HARQ use from it. */
struct onrp_phy_caps {
	uint8_t dect_version;
	uint8_t variant_count; /* entries in variant[] */
	struct {
		uint8_t rx_spatial_streams;
		uint8_t rx_tx_diversity;
		uint8_t mcs_max;                /* highest MCS for RX */
		uint8_t harq_process_count_max;
		uint8_t harq_feedback_delay;    /* subslots: D of 5.5.1 */
		uint8_t mu;                     /* as the modem reports it */
		uint8_t beta;
		uint32_t harq_soft_buf_size;    /* bytes */
	} variant[ONRP_PHY_CAPS_VARIANTS];
	uint32_t supported_bands;  /* bitmap, bit n = band n */
	uint8_t band_count;        /* entries in band[] */
	struct {
		uint8_t group;         /* 0 = ~1.9 GHz, 1 = sub-GHz */
		uint8_t number;
		int8_t rx_gain_db;     /* receiver sensitivity capability */
		uint8_t power_class;
		uint16_t min_carrier;
		uint16_t max_carrier;
	} band[ONRP_PHY_CAPS_BANDS];
	bool valid;       /* capability event received */
	bool bands_valid; /* band event received */
};

/* Latency info read at init (valid == false if the modem didn't answer). */
const struct onrp_phy_latency *onrp_phy_latency(void);

/* Capabilities read at init (valid == false if the modem didn't answer). */
const struct onrp_phy_caps *onrp_phy_caps(void);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_CAPS_H_ */
