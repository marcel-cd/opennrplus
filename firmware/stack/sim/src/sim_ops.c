// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The sim backend's operations, their life cycle in the event queue:
 * start (LBT, on air), end, OP_DONE, cancel on power down. The requests
 * are in sim_req.c.
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "sim_priv.h"

/* ---- Helpers ---------------------------------------------------------------- */

uint32_t sim_lead(const struct sim_node *n, enum onrp_phy_op op)
{
	return n->caps.timing_valid ? n->caps.timing[n->profile].lead[op] : 0;
}

static void ev_done(struct onrp_sim *w, struct sim_node *n, uint32_t handle, uint32_t result)
{
	struct onrp_phy_evt e;

	memset(&e, 0, offsetof(struct onrp_phy_evt, rx));
	e.type = ONRP_PHY_EVT_OP_DONE;
	e.handle = handle;
	(void)w;
	e.time = sim_now_local(n);
	e.result = (uint8_t)result;
	sim_deliver(n, &e);
}

void sim_op_report(struct sim_node *n, uint32_t handle, uint8_t result)
{
	sim_sched(n->w, n->w->now, ev_done, n, handle, result);
}

void sim_op_finish(struct sim_node *n, int ix, uint8_t result)
{
	struct sim_op *o = &n->ops[ix];
	uint32_t handle = o->handle;
	uint64_t now = n->w->now;

	if (o->active && now > o->start) {
		/* The radio's on-time (onrp_sim_node_radio()). */
		uint64_t on = ONRP_MIN(now, o->end) - o->start;

		*(o->kind == SIM_OP_TX ? &n->radio.tx_ticks : &n->radio.rx_ticks) += on;
		if (n->radio.wakes == 0 ||
		    o->start > n->radio_off_at + ONRP_PHY_MS_TO_TICKS(ONRP_SIM_WAKE_GAP_MS)) {
			n->radio.wakes++;
		}
		n->radio_off_at = ONRP_MAX(n->radio_off_at, now);
	}
	o->kind = SIM_OP_FREE;
	o->active = false;
	o->closing = false;
	sim_op_report(n, handle, result);
}

int sim_op_alloc(struct sim_node *n)
{
	for (int i = 0; i < SIM_MAX_OPS; i++) {
		if (n->ops[i].kind == SIM_OP_FREE) {
			return i;
		}
	}
	return -1;
}

void sim_ops_cancel_all(struct sim_node *n)
{
	sim_rx_abort(n);
	for (int i = 0; i < SIM_MAX_OPS; i++) {
		if (n->ops[i].kind != SIM_OP_FREE) {
			sim_op_finish(n, i, ONRP_PHY_ERR_CANCELED);
		}
	}
}

/* ---- Life cycle (event loop) ------------------------------------------------- */

static void ev_start(struct onrp_sim *w, struct sim_node *n, uint32_t ix, uint32_t gen)
{
	struct sim_op *o = &n->ops[ix];

	if (o->kind == SIM_OP_FREE || o->gen != gen) {
		return;
	}
	o->active = true;
	if (o->kind == SIM_OP_RSSI) {
		sim_rssi_start(n, (int)ix);
	} else if (o->kind == SIM_OP_TX) {
		/* LBT (TS 103 636-4 5.3.1): the channel is assessed over the
		 * lbt_period before the fixed start, busy above the caller's
		 * threshold. */
		if (o->tx.lbt_period != 0 &&
		    sim_energy_q1(w, n->ix, o->carrier, o->start - o->tx.lbt_period, o->start) >
			    2 * o->tx.lbt_threshold_dbm) {
			sim_op_finish(n, (int)ix, ONRP_PHY_ERR_LBT_BUSY);
			return;
		}
		/* Half duplex: sending ends any reception in progress. */
		sim_rx_abort(n);
		if (sim_medium_put(w, n, o) < 0) {
			sim_op_finish(n, (int)ix, ONRP_PHY_ERR_RADIO);
		}
	}
}

static void ev_end(struct onrp_sim *w, struct sim_node *n, uint32_t ix, uint32_t gen)
{
	struct sim_op *o = &n->ops[ix];

	(void)w;
	if (o->kind == SIM_OP_FREE || o->gen != gen) {
		return;
	}
	if (o->kind == SIM_OP_RX && n->lock.active && n->lock.op == ix && n->lock.op_gen == gen) {
		/* A packet still arriving when the window ends is lost: the
		 * modem's documentation does not promise to finish it, and on
		 * the nRF9151 board a beacon longer than the window was not
		 * received (4.2d bench test). Conservative on purpose. */
		sim_rx_abort(n);
	}
	sim_op_finish(n, (int)ix, ONRP_PHY_OK);
}

void sim_op_queue(struct sim_node *n, int ix)
{
	struct sim_op *o = &n->ops[ix];

	o->gen = ++n->op_gen;
	o->active = false;
	o->closing = false;
	sim_sched(n->w, o->start, ev_start, n, (uint32_t)ix, o->gen);
	if (o->kind != SIM_OP_RSSI) {
		sim_sched(n->w, o->end, ev_end, n, (uint32_t)ix, o->gen);
	}
}
