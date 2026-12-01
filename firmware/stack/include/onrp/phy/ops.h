// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port: operation requests — TX, RX and RSSI measurements
 * scheduled in stack time (<onrp/phy/types.h>). Scheduled with
 * onrp_phy_tx() / _rx() / _rssi() (<onrp/phy/api.h>); the outcome
 * arrives as ONRP_PHY_EVT_OP_DONE with the request's handle.
 * Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_OPS_H_
#define ONRP_PHY_OPS_H_

#include <stdint.h>

#include <onrp/phy/plcf.h>
#include <onrp/phy/types.h>

#ifdef __cplusplus
extern "C" {
#endif

enum onrp_phy_rx_mode {
	/* Keep receiving until the duration ends. Does not receive type 2
	 * format 000 (HARQ) packets — an nrf91 modem limitation the sim
	 * backend copies, so the MAC plans around it. */
	ONRP_PHY_RX_CONTINUOUS,
	/* Like continuous, but stop after a unicast to us. */
	ONRP_PHY_RX_SEMICONTINUOUS,
	/* Stop after the first successfully received packet. */
	ONRP_PHY_RX_SINGLE_SHOT,
};

/* RSSI-1 reporting interval of an RSSI measurement or an RX operation. */
enum onrp_phy_rssi_interval {
	ONRP_PHY_RSSI_OFF = 0,         /* RX only: no RSSI measurement */
	ONRP_PHY_RSSI_HALF_FRAME = 12, /* one event per 12 slots (5 ms) */
	ONRP_PHY_RSSI_FRAME = 24,      /* one event per frame (10 ms) */
};

/* Which physical header a TX carries (TS 103 636-4 6.2.1). */
enum onrp_phy_hdr {
	/* Type 2, header format 001: no HARQ feedback requested. The
	 * default (0): unicast and broadcast data, RA, Association
	 * Response (5.8.5). */
	ONRP_PHY_HDR_T2_NO_HARQ = 0,
	/* Type 2, header format 000: HARQ feedback requested; .harq
	 * applies (5.5). */
	ONRP_PHY_HDR_T2_HARQ,
	/* Type 1: beacons (5.2.3). No receiver ID, no feedback. */
	ONRP_PHY_HDR_T1,
	ONRP_PHY_HDR_COUNT,
};

/* Zero-initialise and set what you need: the defaults give a type 2
 * format 001 header without feedback. */
struct onrp_phy_tx {
	/* Stack time when the packet goes on air. 0 = as soon as possible
	 * (ONRP_PHY_PROFILE_IMMEDIATE only). With LBT the channel is
	 * assessed during the lbt_period before start_time; the start
	 * stays fixed. */
	uint64_t start_time;
	/* Caller-chosen handle, reported back in ONRP_PHY_EVT_OP_DONE. Unique
	 * among the operations not yet done. */
	uint32_t handle;
	/* 0 = the configured carrier. */
	uint16_t carrier;
	/* Short RD ID of the receiver, or ONRP_PHY_SHORT_ID_BROADCAST.
	 * Type 2 only. */
	uint16_t receiver_id;
	/* Modulation and coding scheme 0..4. */
	uint8_t mcs;
	/* TX power code 0..15 (TS 103 636-4 table 6.2.1-3a);
	 * see onrp_phy_tx_power_dbm(). */
	uint8_t tx_power;
	/* Listen-before-talk period in ticks; 0 = no LBT. Not allowed in
	 * ONRP_PHY_PROFILE_STANDBY_NO_LBT. */
	uint32_t lbt_period;
	/* Channel counts as busy above this RSSI-1 (dBm). */
	int8_t lbt_threshold_dbm;
	/* Physical header type and format; default type 2 / format 001. */
	enum onrp_phy_hdr hdr;
	/* ONRP_PHY_HDR_T2_HARQ only: process, NDI, RV of this DF. */
	struct onrp_phy_harq harq;
	/* Type 2 only: feedback for the receiver's HARQ processes
	 * (6.2.2). Default: format 0, no feedback. */
	struct onrp_phy_fb fb;
	const uint8_t *data;
	uint16_t len;
};

struct onrp_phy_rx {
	/* Stack time when the receiver opens. 0 = immediately
	 * (ONRP_PHY_PROFILE_IMMEDIATE only). A packet whose STF falls into
	 * the window is received to its end. */
	uint64_t start_time;
	uint32_t handle;
	/* How long the receiver stays open, in ticks. */
	uint32_t duration;
	/* 0 = the configured carrier. */
	uint16_t carrier;
	enum onrp_phy_rx_mode mode;
	/* Accept only packets for this Short RD ID (or broadcast);
	 * 0 = accept everything. */
	uint16_t receiver_filter;
	/* Accept every Short Network ID, not only the configured one's
	 * (a pledge searching every network, TS 103 636-4 5.1.4; plan
	 * 5.2c). For beacons: type 1 headers descramble with the 8 LSB
	 * they carry themselves (TS 103 636-3 7.6.6). Default off. */
	bool any_network;
	/* Expected signal level in dBm; 0 = unknown (radio runs fast AGC). */
	int8_t expected_rssi_dbm;
	/* Also measure RSSI-1 while receiving and report it as
	 * ONRP_PHY_EVT_RSSI (last-minute scan, TS 103 636-4 5.1.3).
	 * Default off. */
	enum onrp_phy_rssi_interval rssi_interval;
};

/* RSSI-1 measurement (channel scan, TS 103 636-4 5.1.2): results arrive
 * as ONRP_PHY_EVT_RSSI, one per interval, then OP_DONE. */
struct onrp_phy_rssi {
	/* Stack time when the measurement starts; put it on a subslot
	 * boundary so the values line up with the subslot grid. 0 =
	 * immediately (ONRP_PHY_PROFILE_IMMEDIATE only). */
	uint64_t start_time;
	uint32_t handle;
	/* 0 = the configured carrier. */
	uint16_t carrier;
	/* Measurement length in subslots, 1..297600. SCAN_MEAS_DURATION
	 * (one frame, 7.2) = ONRP_PHY_SUBSLOTS_PER_FRAME. */
	uint32_t subslots;
	/* ONRP_PHY_RSSI_OFF here means ONRP_PHY_RSSI_FRAME. */
	enum onrp_phy_rssi_interval interval;
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_OPS_H_ */
