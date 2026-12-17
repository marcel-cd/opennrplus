// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Beacon mode — the time sync of a battery node, measured before the
 * MAC exists. Design: doc/architecture.org, "Time sync across hops"
 * (option b, a correction field in the ACK). Internals shared by
 * pingpong_ft.c, pingpong_pt.c, pingpong_anchor.c and the settings
 * check in pingpong_cfg.c.
 *
 * The FT owns a slot grid: slot u starts at FT modem time t0 + u * SLOT.
 * Beacon n goes out at slot n * bp (bp = beacon period in slots), uplinks
 * sit halfway between beacons, at slots bp/2 + k * iv (iv = uplink
 * interval, a multiple of bp). Slot numbers are 32 bit (wrap after
 * 20.7 days — fine for a test).
 *
 *   ft  ─[beacon n]──── listen ────[uplink u]───────[ACK]──── listen ───[beacon n+1]
 *                                   STF S            S + offset
 *   pt          sleep ...  TX at its estimate of slot u   RX window ±guard
 *
 * - The FT measures the uplink's STF against its grid, correction =
 *   S - (t0 + u * SLOT), and sends it back in the ACK.
 * - The ACK is timed from the received uplink (S + offset), so it lands
 *   where the PT expects it whatever the PT's error: the PT's ACK window
 *   needs no drift guard, only the chain jitter.
 * - The PT keeps an anchor (FT slot u_a at local time t_a) and the drift
 *   (ppb, > 0: its own clock runs faster than the FT's). Each correction moves the
 *   anchor onto the FT's grid and refines the drift.
 *
 * In the MAC the correction becomes a proprietary IE (TS 103 636-4
 * 6.3.4, IE type 111110 / short 11110); here it is a raw test payload.
 * The ACK timing follows Nordic's reference (STF + delay) rather than the
 * receiver's subslot grid of 5.5.1 — identical for a synced sender; the
 * difference is exactly what the correction reports.
 */

#ifndef PINGPONG_SYNC_H_
#define PINGPONG_SYNC_H_

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/sys/util.h>

#include <onrp/phy.h>

#include "pingpong_priv.h"

/* ---- Wire format (after the common header) --------------------------------- */

/* PP_BEACON: u32 slot of this beacon, u16 beacon period (ms). */
#define BEACON_LEN (PP_MSG_LEN + 6)
/* PP_UPLINK: u32 slot the PT aimed at. */
#define UPLINK_LEN (PP_MSG_LEN + 4)
/* PP_ACK: u32 slot (echo), i32 correction (FT ticks; > 0: the uplink
 * arrived late). Header rssi_2 / snr: the uplink at the FT. */
#define ACK_LEN (PP_MSG_LEN + 8)

/* The FT keeps this much (on top of the scheduling lead) free before each
 * beacon, so the PHY thread can schedule it after the last operation. */
#define FT_MARGIN_TICKS ONRP_PHY_MS_TO_TICKS(1)

/* 10 ms = 24 slots; beacon periods are multiples of 10 ms. */
static inline uint32_t ms_to_slots(uint32_t ms)
{
	return (uint32_t)((uint64_t)ms * ONRP_PHY_SLOTS_PER_FRAME / 10U);
}

static inline uint16_t ack_size(void)
{
	return ACK_LEN;
}

static inline uint16_t uplink_size(void)
{
	return MAX(pp_cfg.size, UPLINK_LEN);
}

/* ---- PT state (pingpong_pt.c, pingpong_anchor.c) ----------------------------- */

struct pp_pt {
	bool synced;     /* running (else scanning for beacons) */
	bool fresh;      /* just synced: pick the first uplink slot */
	uint8_t beacons; /* beacons seen in this scan */
	uint8_t misses;  /* uplinks in a row without an ACK */
	uint16_t ft_id;
	uint32_t bp_slots;
	uint32_t iv_slots;
	uint32_t scan_seq;
	/* FT slot u -> local modem time: t_a + (u - u_a) * SLOT * (1 + drift) */
	uint32_t u_a;
	uint64_t t_a;
	bool anchor_from_ack; /* else from a beacon (offset by the chain delay) */
	int32_t drift_ppb;
	/* current uplink */
	uint32_t seq;
	uint32_t u;
	uint64_t t;
	bool ack_seen;
};

extern struct pp_pt pp_pt;

/* ---- PT anchor + drift (pingpong_anchor.c) ----------------------------------- */

/* `ticks` scaled by the drift estimate. */
int64_t pp_pt_drift_scale(int64_t ticks);
/* Local modem time at which the FT's slot u starts. */
uint64_t pp_pt_local_time(uint32_t u);
/* First FT slot starting at or after local time t (approximate). */
uint32_t pp_pt_slot_at(uint64_t t);
/* First uplink slot (bp/2 + k * iv) at or after u_min. */
uint32_t pp_pt_first_slot(uint32_t u_min);
/* A beacon arrived while scanning: first one anchors, second one adds
 * the drift. */
void pp_pt_on_beacon(const struct onrp_phy_evt *evt, const struct pp_msg *m);
/* The ACK of the current uplink: re-anchor on the FT's grid, refine the
 * drift. */
void pp_pt_on_ack(const struct onrp_phy_evt *evt, const struct pp_msg *m);

#endif /* PINGPONG_SYNC_H_ */
