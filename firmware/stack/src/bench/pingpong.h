// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * pingpong — PHY bring-up and measurement tool.
 *
 * Ping-pong: one board pings, the other pongs. Everything is scheduled
 * in stack time (the modem's clock on the nrf91):
 *
 *   pinger:  TX ping at T ............ RX window around T + offset
 *   ponger:  RX ... ping STF at S ..... TX pong at S + offset
 *
 * The pong arrives at the pinger at T + offset regardless of the two
 * clocks, so the deviation measures the timing accuracy, and the
 * pinger's radio is only on for the ping and a short window.
 *
 * Beacon mode (pingpong_ft.c / pingpong_pt.c, design in pingpong_sync.h):
 * the time sync of a battery node.
 *
 *   ft:  beacon every beacon_ms on its slot grid, listens in between,
 *        answers each uplink with an ACK carrying the uplink's timing
 *        error (the correction)
 *   pt:  syncs to two beacons (offset + drift), then only wakes for its
 *        uplink and the ACK; each correction re-anchors its copy of the
 *        FT's grid and refines the drift estimate
 *
 * No MAC: the payload follows the physical header directly. See
 * doc/node/pingpong.org.
 */

#ifndef PINGPONG_H_
#define PINGPONG_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/phy.h>

struct pingpong_cfg {
	uint32_t interval_ms; /* pinger: time between pings; pt: between uplinks */
	uint16_t offset_slots; /* pong / ACK goes on air this many slots after the ping / uplink */
	uint16_t guard_us;    /* pinger / pt RX window: opens this early, closes this late */
	uint16_t lead_us;     /* minimum time from "now" to a scheduled operation */
	uint16_t size;        /* payload bytes per ping / uplink (the pong echoes the ping's) */
	uint16_t peer;        /* pinger: ponger's short ID, 0xFFFF = any */
	uint16_t beacon_ms;   /* ft: beacon period, multiple of 10 ms */
	uint8_t mcs;          /* pinger / pt / ft beacons: MCS 0..4 (answers use the request's) */
	uint8_t tx_power;     /* TX power code 0..15 */
	uint8_t profile;      /* PINGPONG_PROFILE_AUTO (per role) or enum onrp_phy_profile */
	bool lbt;             /* listen before pings, uplinks and beacons */
	bool verbose;         /* log every exchange */
};

enum pingpong_role {
	PINGPONG_IDLE,
	PINGPONG_PING,
	PINGPONG_PONG,
	PINGPONG_FT,
	PINGPONG_PT,
};

struct pingpong_stats {
	uint8_t role;      /* enum pingpong_role of the current / last run */
	uint32_t sent;     /* pinger: pings, ponger: pongs, ft: ACKs, pt: uplinks */
	uint32_t received; /* pinger: pongs, ponger: pings, ft: uplinks, pt: ACKs */
	uint32_t lost;     /* pinger / pt: RX windows without the answer */
	uint32_t tx_err;   /* TX operations the modem reported as failed */
	uint32_t rx_err;   /* packets with header or payload CRC errors */
	uint32_t late;     /* operations dropped or moved because we were late */
	uint32_t resyncs;  /* pt: sync lost, back to scanning for beacons */
	int last_err;      /* last error: > 0 enum onrp_phy_result, < 0 errno */
	/* Stack ticks. pinger: pong arrival vs. the planned T + offset.
	 * ft / pt: the correction, i.e. uplink arrival vs. the FT's grid. */
	int32_t dev_min;
	int32_t dev_max;
	int64_t dev_sum;
	/* pt: how much faster our radio clock runs than the FT's, ppb. */
	int32_t drift_ppb;
	bool drift_valid;
	/* Sums for averages: RSSI-2 in 0.5 dB, SNR in 0.25 dB steps.
	 * near = measured here, far = measured by the peer (pinger / pt). */
	int32_t rssi_near_sum;
	int32_t rssi_far_sum;
	int32_t snr_near_sum;
	int32_t snr_far_sum;
};

/* cfg.profile: each role picks its power profile when it starts. */
#define PINGPONG_PROFILE_AUTO 0xFF

/* phy: the radio the tool runs on. */
void pingpong_init(struct onrp_phy *phy);

/* The radio given to pingpong_init(). */
struct onrp_phy *pingpong_phy(void);

/* PHY event callback (runs in the backend's event thread). */
void pingpong_on_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user);

/* count = 0: run until stopped. */
int pingpong_start_ping(uint32_t count);
int pingpong_start_pong(void);
int pingpong_start_ft(void);
int pingpong_start_pt(uint32_t count);
int pingpong_stop(void);

/* PHY is up and commands are accepted. */
bool pingpong_ready(void);
enum pingpong_role pingpong_role(void);

/* Settings. Change only while idle (except `verbose`). */
struct pingpong_cfg *pingpong_cfg(void);

/* Check the settings for role `r` against each other and the profile.
 * Returns 0 or -EINVAL and writes the reason into `why`. */
int pingpong_cfg_check(enum pingpong_role r, const char **why);

void pingpong_stats_get(struct pingpong_stats *out);
void pingpong_stats_reset(void);

/* Power profile role `r` runs in: cfg.profile, or with AUTO the role's
 * own — ft / pong (mains, listening): immediate; pt / ping (battery):
 * standby without LBT, standby with LBT when LBT is on. */
enum onrp_phy_profile pingpong_profile_for(enum pingpong_role r);

/* Minimum scheduling lead in use (ticks): max(lead_us, the radio's
 * lead for TX and RX in the current profile). */
uint64_t pingpong_lead_ticks(void);

#endif /* PINGPONG_H_ */
