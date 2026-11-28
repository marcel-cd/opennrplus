// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ simulator — many radios in one process, in virtual time, plain
 * C (doc/stack/sim.md). The pieces:
 *
 *  - Clock and queue: virtual stack time (1 / 69.12 MHz ticks), a
 *    discrete-event queue; equal times run in the order they were
 *    queued, so a run is a function of the seed.
 *  - Channel: per-node positions with a log-distance path loss, or a
 *    path loss set per pair; TX power -> RSSI-2, noise floor -> SNR;
 *    a reception fails when another transmission on the carrier
 *    overlaps it with less than the capture margin below it, or the
 *    SNR is below what the MCS needs; half duplex.
 *  - sim PHY backend: one struct onrp_phy per node implementing the
 *    port (<onrp/phy/port.h>): TX / RX windows, LBT against the medium,
 *    RSSI-1 measurement, the HARQ responder at header time with the
 *    response at subslot n + D + 1 (TS 103 636-4 5.5.1).
 *  - MAC hosting: an environment for MAC core instances (timers in the
 *    queue, now() = virtual time, a seeded random(), logs, indications).
 *
 * Not modelled: clock offset / drift between nodes, multipath and
 * frequency selectivity, adjacent-channel leakage, partial overlaps
 * weighted by time, AGC, real decoding (a reception is a threshold
 * test), RSSI reporting during RX, the radio's CPU time.
 */

#ifndef ONRP_SIM_H_
#define ONRP_SIM_H_

#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/phy.h>
#include <onrp/sim/state.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- World -------------------------------------------------------------- */

/* Defaults: seed 1, noise floor -105 dBm (thermal noise of 1.728 MHz
 * plus a 7 dB noise figure), capture 6 dB, 38 dB at 1 m (free space at
 * 1.9 GHz), exponent 3.0, no fading. */
void onrp_sim_cfg_defaults(struct onrp_sim_cfg *c);

/* Empty world at time 0; cfg == NULL: the defaults. */
void onrp_sim_init(struct onrp_sim *w, const struct onrp_sim_cfg *cfg);

/* Log hook for the MAC instances (and the simulator's own warnings). */
void onrp_sim_log_set(struct onrp_sim *w, onrp_sim_log_cb_t cb, void *user);

/* ---- Nodes and channel ---------------------------------------------------- */

struct onrp_sim_node_cfg {
	int32_t x_mm;                      /* position */
	int32_t y_mm;
	const struct onrp_phy_caps *caps;  /* NULL = the sim defaults */
};

/* Add a node; returns its index or -ENOMEM. */
int onrp_sim_node_add(struct onrp_sim *w, const struct onrp_sim_node_cfg *nc);

/* The node's radio (sim backend). Initialise it with onrp_phy_init(),
 * or let onrp_sim_mac_attach() do it. */
struct onrp_phy *onrp_sim_phy(struct onrp_sim *w, int node);

/* Path loss a <-> b in 0.5 dB steps, replacing the positions' value;
 * ONRP_SIM_LOSS_BLOCKED: the two never hear each other. */
#define ONRP_SIM_LOSS_BLOCKED INT16_MAX
void onrp_sim_link_loss_set(struct onrp_sim *w, int a, int b, int16_t loss_q1);
int16_t onrp_sim_link_loss(const struct onrp_sim *w, int a, int b);

/* What node `rx` receives from a TX at `tx_power_dbm` by node `tx`,
 * 0.5 dBm steps (without fading). */
int16_t onrp_sim_rx_power_q1(const struct onrp_sim *w, int tx, int rx, int tx_power_dbm);

/* ---- Running ---------------------------------------------------------------- */

static inline uint64_t onrp_sim_now(const struct onrp_sim *w)
{
	return w->now;
}

/* Run every event up to and including `t`; the clock ends at t.
 * Returns the number of events run. */
uint32_t onrp_sim_run_until(struct onrp_sim *w, uint64_t t);

static inline uint32_t onrp_sim_run_for(struct onrp_sim *w, uint64_t d)
{
	return onrp_sim_run_until(w, w->now + d);
}

/* ---- MAC instances ------------------------------------------------------------ */

struct onrp_sim_mac_cfg {
	enum onrp_mac_role role;
	uint32_t long_id;
	const struct onrp_mac_cfg *mac_cfg;  /* NULL = the defaults */
	struct onrp_phy_cfg phy;             /* network ID, carrier, profile */
	onrp_sim_ind_cb_t indicate;          /* may be NULL */
	void *user;
};

/* Initialise the node's radio with its events going to `mac`, and the
 * MAC on the simulator's environment. Start it with onrp_mac_start(). */
int onrp_sim_mac_attach(struct onrp_sim *w, int node, struct onrp_mac *mac,
			const struct onrp_sim_mac_cfg *mc);

/* ---- Trace ---------------------------------------------------------------------- */

/* Every transmission put on the medium and every event handed to a
 * radio's callback goes into a running hash: same seed and scenario,
 * same hash. */
static inline uint32_t onrp_sim_trace_hash(const struct onrp_sim *w)
{
	return w->trace_hash;
}

static inline uint32_t onrp_sim_trace_count(const struct onrp_sim *w)
{
	return w->trace_n;
}

/* Events dropped or transmissions refused because a fixed table was
 * full (SIM_MAX_EVENTS, SIM_MAX_TX): 0 in a sound scenario. */
static inline uint32_t onrp_sim_overflows(const struct onrp_sim *w)
{
	return w->overflows;
}

#ifdef __cplusplus
}
#endif

#endif /* ONRP_SIM_H_ */
