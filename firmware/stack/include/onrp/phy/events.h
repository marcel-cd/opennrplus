// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY: events — what the PHY event thread hands to the callback
 * registered with onrp_phy_init().
 * Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_EVENTS_H_
#define ONRP_PHY_EVENTS_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/phy/plcf.h>
#include <onrp/phy/types.h>

#ifdef __cplusplus
extern "C" {
#endif

enum onrp_phy_evt_type {
	/* A packet was received (physical header + payload). */
	ONRP_PHY_EVT_RX,
	/* A packet was detected but its header or payload failed CRC. */
	ONRP_PHY_EVT_RX_ERR,
	/* An RX, TX or RSSI operation ended (successfully or not). */
	ONRP_PHY_EVT_OP_DONE,
	/* RSSI-1 values of an RSSI operation or an RX with rssi_interval. */
	ONRP_PHY_EVT_RSSI,
};

enum onrp_phy_rx_err {
	ONRP_PHY_RX_ERR_HEADER = 1,
	ONRP_PHY_RX_ERR_PAYLOAD = 2,
};

struct onrp_phy_rx_info {
	/* Modem time of the received packet's STF (its start on air). */
	uint64_t stf_time;
	/* The decoded physical header. RX_ERR: only for payload errors. */
	struct onrp_phy_plcf plcf;
	/* RSSI-2 in 0.5 dBm steps (Q14.1) and SNR in 0.25 dB steps (Q13.2). */
	int16_t rssi_2;
	int16_t snr;
	uint16_t len;     /* bytes in data[] */
	bool truncated;   /* payload was longer than CONFIG_ONRP_PHY_RX_MAX_LEN */
	uint8_t data[CONFIG_ONRP_PHY_RX_MAX_LEN];
};

/* RSSI-1 values in dBm, one per subslot: the highest of the subslot's
 * 5 symbol measurements, which is what the scan classifies by
 * (TS 103 636-4 5.1.2 step 3). */
#define ONRP_PHY_RSSI_NOT_MEASURED  0   /* no symbol of the subslot measured */
#define ONRP_PHY_RSSI_MAX_SUBSLOTS  ONRP_PHY_SUBSLOTS_PER_FRAME

struct onrp_phy_rssi_info {
	/* Modem time where subslot[0] starts. */
	uint64_t start_time;
	uint16_t carrier;
	uint8_t n;        /* values in subslot[] */
	bool truncated;   /* the modem reported more than fits */
	/* -140..-1 dBm; ONRP_PHY_RSSI_NOT_MEASURED; > 0 = saturated
	 * (very strong, always busy). */
	int8_t subslot[ONRP_PHY_RSSI_MAX_SUBSLOTS];
};

struct onrp_phy_evt {
	enum onrp_phy_evt_type type;
	/* Handle of the operation this event belongs to. */
	uint32_t handle;
	/* Modem time when the modem reported the event. */
	uint64_t time;
	/* OP_DONE: modem result (0 = success, see onrp_phy_err_str()), or
	 * a negative errno if a HARQ response never reached the modem
	 * (temp/voltage not valid then);
	 * RX_ERR: enum onrp_phy_rx_err. */
	int err;
	union {
		struct onrp_phy_rx_info rx;     /* RX, RX_ERR (rssi/snr/stf only for header errors) */
		struct onrp_phy_rssi_info rssi; /* RSSI */
		struct {
			int16_t temp_c;
			uint16_t voltage_mv;
		} op;                            /* OP_DONE */
	};
};

/* Runs in the PHY event thread. Keep it short; it may call any
 * onrp_phy_* function except onrp_phy_init(). */
typedef void (*onrp_phy_evt_cb_t)(const struct onrp_phy_evt *evt);

/* Events dropped because the PHY event queue was full. */
uint32_t onrp_phy_dropped_events(void);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_EVENTS_H_ */
