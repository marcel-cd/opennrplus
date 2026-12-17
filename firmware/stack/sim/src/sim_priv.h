// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the simulator, shared by its files. Not an API.
 *
 *   sim_queue.c     event queue, the run loop
 *   sim_world.c     world, nodes, randomness, trace, log
 *   sim_clock.c     node clocks: offset and drift, local <-> world time
 *   sim_channel.c   path loss, received power, reception quality, energy
 *   sim_interf.c    background interferers per carrier
 *   sim_medium.c    transmissions on air, receivers locking on
 *   sim_radio.c     sim backend: operations table, control calls
 *   sim_req.c       sim backend: TX / RX / RSSI requests, cancel
 *   sim_ops.c       sim backend: operation life cycle, OP_DONE
 *   sim_rx.c        sim backend: receptions (header, payload)
 *   sim_harq.c      sim backend: HARQ responder and response
 *   sim_rssi.c      sim backend: RSSI-1 measurement
 *   sim_env.c       environment of hosted MAC instances
 *
 * Rules: a radio's callback runs from the event loop only, never inside
 * one of its own operations (onrp/phy/port.h). Inside the simulator
 * (queue, medium, ops) times are world times; the backend converts at
 * its edges to the node's own clock (requests in, events out).
 */

#ifndef ONRP_SIM_PRIV_H_
#define ONRP_SIM_PRIV_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/sim.h>

/* Header (PCC) decoded this long after the STF: STF plus the PCC
 * symbols (impl., model). */
#define SIM_PCC_TICKS        (2U * ONRP_PHY_SYMBOL_TICKS)
/* A transmission stays on the medium this long after it ended, for
 * receptions and RSSI measurements that overlapped it. */
#define SIM_TX_RETAIN_TICKS  (2U * ONRP_PHY_FRAME_TICKS)

/* ---- sim_queue.c ---------------------------------------------------------- */

void sim_sched(struct onrp_sim *w, uint64_t t, sim_fn_t fn, struct sim_node *n, uint32_t a,
	       uint32_t b);

/* ---- sim_world.c ---------------------------------------------------------- */

uint64_t sim_rand64(uint64_t *state);
/* Add bytes to the trace hash. */
void sim_trace(struct onrp_sim *w, const void *p, size_t len);
void sim_logf(struct onrp_sim *w, int node, const char *fmt, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 3, 4)))
#endif
	;

/* ---- sim_clock.c, sim_interf.c ------------------------------------------- */

/* World time -> the node's clock, and back (earliest world time at which
 * the node's clock reads >= local). */
uint64_t sim_local(const struct sim_node *n, uint64_t world);
uint64_t sim_world(const struct sim_node *n, uint64_t local);
/* The node's clock now. */
uint64_t sim_now_local(const struct sim_node *n);
/* Strongest interferer on `carrier` during [t0, t1), 0.5 dBm, or
 * INT16_MIN if none is on. */
int16_t sim_interf_q1(const struct onrp_sim *w, uint16_t carrier, uint64_t t0, uint64_t t1);

/* ---- sim_channel.c -------------------------------------------------------- */

/* Received power of transmission t at node r, 0.5 dBm, with fading. */
int16_t sim_power_at_q1(const struct onrp_sim *w, const struct sim_tx *t, int r);

struct sim_quality {
	int16_t rssi_q1;  /* RSSI-2 of the wanted signal, 0.5 dBm */
	int16_t snr_q2;   /* against noise and the strongest interferer, 0.25 dB */
	bool clean;       /* no overlap within the capture margin, r not sending */
};

/* Reception of t at r over [t0, t1). */
void sim_quality(const struct onrp_sim *w, const struct sim_tx *t, int r, uint64_t t0,
		 uint64_t t1, struct sim_quality *q);
/* Strongest power on `carrier` at r over [t0, t1), r's own excluded;
 * the noise floor if nothing is on air. 0.5 dBm. */
int16_t sim_energy_q1(const struct onrp_sim *w, int r, uint16_t carrier, uint64_t t0,
		      uint64_t t1);
/* Detection (STF), header and payload thresholds of the model. */
bool sim_detectable(int16_t snr_q2);
bool sim_header_ok(const struct sim_quality *q);
bool sim_payload_ok(const struct sim_quality *q, uint8_t mcs);

/* ---- sim_medium.c ----------------------------------------------------------- */

/* Put the TX of op on air from n; returns the medium slot or -1. */
int sim_medium_put(struct onrp_sim *w, struct sim_node *n, const struct sim_op *op);
/* The medium slot if it still holds transmission `id`, else NULL. */
const struct sim_tx *sim_medium_get(const struct onrp_sim *w, uint16_t slot, uint32_t id);

/* ---- sim_radio.c, sim_ops.c --------------------------------------------------- */

extern const struct onrp_phy_ops sim_phy_ops;
void sim_radio_reset(struct sim_node *n);
/* The carrier is in one of the radio's bands. */
bool sim_carrier_ok(const struct sim_node *n, uint16_t c);

/* Hand an event to the radio's callback (and the trace). */
void sim_deliver(struct sim_node *n, const struct onrp_phy_evt *e);
/* sim_stall.c: the event waits (or is dropped): its thread is held up. */
bool sim_stall_hold(struct sim_node *n, const struct onrp_phy_evt *e);
/* OP_DONE for `handle` from the event loop, at the current time. */
void sim_op_report(struct sim_node *n, uint32_t handle, uint8_t result);
/* End op with `result`: free the slot, then sim_op_report(). */
void sim_op_finish(struct sim_node *n, int op, uint8_t result);
/* The radio's lead for `op` and its gap in the current profile. */
uint32_t sim_lead(const struct sim_node *n, enum onrp_phy_op op);
/* Free slot index or -1. */
int sim_op_alloc(struct sim_node *n);
/* Queue the start and end of a filled-in op. */
void sim_op_queue(struct sim_node *n, int op);
/* Cancel everything (power down). */
void sim_ops_cancel_all(struct sim_node *n);

int sim_op_tx(struct onrp_phy *phy, const struct onrp_phy_tx *tx);
int sim_op_rx(struct onrp_phy *phy, const struct onrp_phy_rx *rx);
int sim_op_rssi(struct onrp_phy *phy, const struct onrp_phy_rssi *rssi);
int sim_op_cancel(struct onrp_phy *phy, uint32_t handle);

/* ---- sim_rx.c --------------------------------------------------------------------- */

/* A transmission started: lock r on it if r is listening for it. */
void sim_rx_offer(struct onrp_sim *w, struct sim_node *r, uint16_t slot);
/* Drop the reception r is locked on (cancel, power down). */
void sim_rx_abort(struct sim_node *r);
/* ---- sim_harq.c, sim_rssi.c ------------------------------------------------------- */

/* A valid header that may ask r for HARQ feedback. */
void sim_harq_respond(struct sim_node *r, const struct sim_tx *t, const struct onrp_phy_plcf *h,
		      const struct sim_quality *q);
/* The payload of reception tx_id passed: its response says ACK. */
void sim_harq_ack(struct sim_node *r, uint32_t tx_id);
/* An RSSI op started: queue its reports. */
void sim_rssi_start(struct sim_node *n, int op);

#endif /* ONRP_SIM_PRIV_H_ */
