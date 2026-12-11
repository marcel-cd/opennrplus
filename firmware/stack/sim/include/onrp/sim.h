// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ simulator — many radios in one process, in virtual time, plain
 * C (doc/simulator/scenarios.org). The pieces:
 *
 *  - Clock and queue: virtual stack time (1 / 69.12 MHz ticks), a
 *    discrete-event queue; equal times run in the order they were
 *    queued, so a run is a function of the seed.
 *  - Clocks: every node has its own, with an offset and a drift (ppb)
 *    against the world's; a radio and its MAC see only their own
 *    (scheduling, timestamps, timers).
 *  - Channel: per-node positions with a log-distance path loss, or a
 *    path loss set per pair; TX power -> RSSI-2, noise floor -> SNR;
 *    a reception fails when another transmission on the same carrier
 *    (or a background interferer there) overlaps it with less than the
 *    capture margin below it, or the SNR is below what the MCS needs;
 *    other carriers do not interfere; half duplex.
 *  - sim PHY backend: one struct onrp_phy per node implementing the
 *    port (<onrp/phy/port.h>): TX / RX windows, LBT against the medium,
 *    RSSI-1 measurement, the HARQ responder at header time with the
 *    response at subslot n + D + 1 (TS 103 636-4 5.5.1).
 *  - MAC hosting: an environment for MAC core instances (timers in the
 *    queue, now() = virtual time, a seeded random(), logs, indications).
 *
 * Not modelled: clock jitter, propagation delay, multipath and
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
	uint64_t clock_offset;             /* the node's clock at world time 0, ticks */
	int32_t clock_ppb;                 /* its rate error, ±ONRP_SIM_CLOCK_PPB_MAX */
};

/* Add a node; returns its index or -ENOMEM (-EINVAL: clock_ppb). */
int onrp_sim_node_add(struct onrp_sim *w, const struct onrp_sim_node_cfg *nc);

/* Move a node (a simulator's user drags it): the path loss to every other
 * node follows, except where onrp_sim_link_loss_set() fixed it. -EINVAL. */
int onrp_sim_node_move(struct onrp_sim *w, int node, int32_t x_mm, int32_t y_mm);

/* ---- Clocks ------------------------------------------------------------------ */

/* A node's clock runs (1 + ppb / 1e9) times as fast as the world's:
 *   local = offset + world + world × ppb / 1e9   (integer, monotonic)
 * Its radio and MAC live in local time: onrp_phy_time_get(), every
 * start_time, stf_time, event time and MAC timer. Deterministic (set,
 * not drawn). 20 ppm = ONRP_SIM_PPM(20). Set before the node runs. */
#define ONRP_SIM_PPM(ppm)        ((int32_t)(ppm) * 1000)
#define ONRP_SIM_CLOCK_PPB_MAX   ONRP_SIM_PPM(1000)
int onrp_sim_node_clock_set(struct onrp_sim *w, int node, uint64_t offset, int32_t ppb);
/* World time -> the node's time, and back (the earliest world time at
 * which the node's clock reads >= local). */
uint64_t onrp_sim_local_time(const struct onrp_sim *w, int node, uint64_t world);
uint64_t onrp_sim_global_time(const struct onrp_sim *w, int node, uint64_t local);

/* The node's radio (sim backend). Initialise it with onrp_phy_init(),
 * or let onrp_sim_mac_attach() do it. */
struct onrp_phy *onrp_sim_phy(struct onrp_sim *w, int node);

/* Path loss a <-> b in 0.5 dB steps, replacing the positions' value;
 * ONRP_SIM_LOSS_BLOCKED: the two never hear each other. */
#define ONRP_SIM_LOSS_BLOCKED INT16_MAX
void onrp_sim_link_loss_set(struct onrp_sim *w, int a, int b, int16_t loss_q1);
int16_t onrp_sim_link_loss(const struct onrp_sim *w, int a, int b);

/* A background interferer (struct onrp_sim_interferer, in
 * <onrp/sim/state.h>): RSSI-1, LBT and receptions on its carrier see
 * it; up to SIM_MAX_INTERF. Returns its index, -ENOMEM or -EINVAL. */
int onrp_sim_interferer_add(struct onrp_sim *w, const struct onrp_sim_interferer *i);
/* Every interferer off (a jammed channel is free again). */
void onrp_sim_interferers_clear(struct onrp_sim *w);

/* Fault injection: the payload of the next n transmissions of `node`
 * fails at every receiver (CRC error, the header still decodes): a HARQ
 * response says NACK (TS 103 636-4 5.5.2). Not traced. */
void onrp_sim_payload_drop(struct onrp_sim *w, int node, uint8_t n);
/* Fault injection: node's event thread held up for ms (a flash erase in
 * it, plan 7.1c): its events wait; a queue of cap, the others dropped —
 * every OP_DONE kept with keep_done (the port's contract). One at a time.
 * Events dropped so far (*op_done: OP_DONEs among them). */
void onrp_sim_node_stall(struct onrp_sim *w, int node, uint32_t ms, uint8_t cap, bool keep_done);
uint32_t onrp_sim_stall_dropped(const struct onrp_sim *w, uint32_t *op_done);

/* Fault injection (on): node `rx` no longer receives the PLCF type 2
 * packets of node `tx` — its unicasts: association answers, data, HARQ
 * feedback — while its beacons (type 1) still arrive; off: again. Not
 * traced (plan 4.11: answers that never come). */
void onrp_sim_unicast_block(struct onrp_sim *w, int tx, int rx, bool on);
/* Fault injection (on): node `rx` no longer receives the PLCF type 1
 * packets of node `tx` — its beacons — while its unicasts still arrive;
 * off: again (a parent whose radio skips its beacons, plan 7.1c). */
void onrp_sim_beacon_block(struct onrp_sim *w, int tx, int rx, bool on);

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
	struct onrp_mac_fixed fixed;         /* the network's fixed settings (4.10) */
	struct onrp_phy_cfg phy;             /* network ID, carrier, profile */
	onrp_sim_ind_cb_t indicate;          /* may be NULL */
	void *user;
};

/* Initialise the node's radio with its events going to `mac`, and the
 * MAC on the simulator's environment. Start it with onrp_mac_start(). */
int onrp_sim_mac_attach(struct onrp_sim *w, int node, struct onrp_mac *mac,
			const struct onrp_sim_mac_cfg *mc);
/* The same on a radio interface the caller provides (onrp_phy_init() is
 * called on it): a router's two instances share the node's radio
 * through <onrp/phy/mux.h> (plan 4.5). `slot` 0 or 1, each with its own
 * environment and timer; onrp_sim_mac_attach() is slot 0 on the node's
 * own radio. */
int onrp_sim_mac_attach_phy(struct onrp_sim *w, int node, int slot, struct onrp_mac *mac,
			    struct onrp_phy *phy, const struct onrp_sim_mac_cfg *mc);

/* ---- Trace ---------------------------------------------------------------------- */

/* A node's radio on-time since the world began (struct onrp_sim_radio,
 * state.h): what an estimate of its current starts from. */
void onrp_sim_node_radio(const struct onrp_sim *w, int node, struct onrp_sim_radio *r);

/* A watcher of the air: every transmission as it is put on the medium,
 * every reception as it ends at a node (struct onrp_sim_air, state.h). It
 * looks on: the run and its trace hash are the same with and without it. */
void onrp_sim_air_watch(struct onrp_sim *w, onrp_sim_air_cb_t cb, void *user);

/* What runs on a node beside its MAC (an app's timers, its hooks from a
 * queue): cb(user, node) at the time onrp_sim_wake_at() asked for, in the
 * run between the radio's events. A wake-up asked twice comes twice. */
void onrp_sim_wake_set(struct onrp_sim *w, onrp_sim_wake_cb_t cb, void *user);
void onrp_sim_wake_at(struct onrp_sim *w, int node, uint64_t t);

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
