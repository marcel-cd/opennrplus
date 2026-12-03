// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The sim backend's requests: TX / RX / RSSI, cancel. Like the nrf91
 * modem, a request that is wrong in itself returns an errno; one that
 * cannot run as asked (late, conflicting, outside the bands) is
 * accepted and ends in an OP_DONE with the reason (sim_ops.c runs it).
 * Requests are in the node's clock; the ops keep world times.
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "sim_priv.h"

/* Clearing an op up to its TX payload covers every field of every kind
 * (the RX and RSSI parts are shorter than the TX header part). */
#define SIM_OP_CLEAR offsetof(struct sim_op, tx.data)

/* ---- Checks ------------------------------------------------------------------ */

static uint32_t sim_gap(const struct sim_node *n)
{
	return n->caps.timing_valid ? n->caps.timing[n->profile].gap : 0;
}

/* Where the radio becomes busy for op, in the node's clock: TX with LBT
 * listens first. */
static uint64_t busy_from(const struct sim_op *o)
{
	return o->kind == SIM_OP_TX ? o->lstart - o->tx.lbt_period : o->lstart;
}

/* In the node's clock, as a radio checks its own operations: its gap is
 * so many of its ticks (a drifting clock's gap is not as long in world
 * time — found with routers, plan 4.5). */
static bool conflicts(const struct sim_node *n, int ix)
{
	const struct sim_op *o = &n->ops[ix];
	uint64_t from = busy_from(o);
	uint32_t gap = sim_gap(n);

	for (int i = 0; i < SIM_MAX_OPS; i++) {
		const struct sim_op *p = &n->ops[i];

		if (i == ix || p->kind == SIM_OP_FREE) {
			continue;
		}
		if (p->handle == o->handle) {
			return true; /* handle in use */
		}
		if (from < p->lend + gap && busy_from(p) < o->lend + gap) {
			return true;
		}
	}
	return false;
}

/* Checks every accepted request goes through: late, conflicting, a
 * carrier outside the bands -> OP_DONE with the reason. */
static int submit(struct sim_node *n, int ix, enum onrp_phy_op op)
{
	struct sim_op *o = &n->ops[ix];

	if (!sim_carrier_ok(n, o->carrier)) {
		sim_op_finish(n, ix, ONRP_PHY_ERR_INVALID);
	} else if (busy_from(o) < sim_now_local(n) + sim_lead(n, op)) {
		sim_op_finish(n, ix, ONRP_PHY_ERR_LATE);
	} else if (conflicts(n, ix)) {
		sim_op_finish(n, ix, ONRP_PHY_ERR_CONFLICT);
	} else {
		sim_op_queue(n, ix);
	}
	return 0;
}

/* ---- Requests ------------------------------------------------------------------ */

static struct sim_node *ready_node(struct onrp_phy *phy)
{
	struct sim_node *n = (struct sim_node *)phy->ctx;

	return (n->inited && n->power == ONRP_PHY_POWER_ON) ? n : NULL;
}

/* start_time 0 = immediately: only with the radio ready (IMMEDIATE).
 * *start is in the node's clock. */
static int start_of(struct sim_node *n, uint64_t want, enum onrp_phy_op op, uint64_t *start)
{
	if (want == 0 && n->profile != ONRP_PHY_PROFILE_IMMEDIATE) {
		return -ENOTSUP;
	}
	*start = want != 0 ? want : sim_now_local(n) + sim_lead(n, op);
	return 0;
}

/* An op from local start to local start + d, in world time. */
static void span_set(const struct sim_node *n, struct sim_op *o, uint64_t start, uint64_t d)
{
	o->lstart = start;
	o->lend = start + d;
	o->start = sim_world(n, start);
	o->end = sim_world(n, start + d);
}

int sim_op_tx(struct onrp_phy *phy, const struct onrp_phy_tx *tx)
{
	struct sim_node *n = ready_node(phy);
	struct onrp_phy_plcf h;
	uint8_t raw[ONRP_PHY_PLCF_MAX_LEN];
	uint64_t start = 0;
	int err;

	if (n == NULL) {
		return -EAGAIN;
	}
	if (tx == NULL) {
		return -EINVAL;
	}
	if (tx->lbt_period != 0 && (n->profile == ONRP_PHY_PROFILE_STANDBY_NO_LBT)) {
		return -ENOTSUP;
	}
	if (tx->lbt_period != 0 &&
	    (tx->lbt_period < ONRP_PHY_LBT_PERIOD_MIN || tx->lbt_period > ONRP_PHY_LBT_PERIOD_MAX)) {
		return -EINVAL;
	}
	err = onrp_phy_tx_plcf(tx, n->network_id, n->short_id, &h);
	if (err == 0 && onrp_phy_plcf_pack(&h, raw) < 0) {
		err = -EINVAL;
	}
	if (err == 0) {
		err = start_of(n, tx->start_time, ONRP_PHY_OP_TX, &start);
	}
	if (err) {
		return err;
	}
	if (tx->start_time == 0) {
		start += tx->lbt_period;
	}

	int ix = sim_op_alloc(n);

	if (ix < 0) {
		return -ENOMEM;
	}

	struct sim_op *o = &n->ops[ix];

	memset(o, 0, SIM_OP_CLEAR);
	o->kind = SIM_OP_TX;
	o->handle = tx->handle;
	o->carrier = tx->carrier != 0 ? tx->carrier : n->carrier;
	span_set(n, o, start, (uint64_t)h.subslots * ONRP_PHY_SUBSLOT_TICKS);
	o->tx.plcf = h;
	o->tx.lbt_period = tx->lbt_period;
	o->tx.lbt_threshold_dbm = tx->lbt_threshold_dbm;
	o->tx.len = (uint16_t)ONRP_MIN((size_t)tx->len, sizeof(o->tx.data));
	memcpy(o->tx.data, tx->data, o->tx.len);
	return submit(n, ix, ONRP_PHY_OP_TX);
}

int sim_op_rx(struct onrp_phy *phy, const struct onrp_phy_rx *rx)
{
	struct sim_node *n = ready_node(phy);
	uint64_t start = 0;

	if (n == NULL) {
		return -EAGAIN;
	}
	if (rx == NULL || rx->duration == 0 || rx->mode > ONRP_PHY_RX_SINGLE_SHOT) {
		return -EINVAL;
	}
	if (rx->rssi_interval != ONRP_PHY_RSSI_OFF) {
		return -ENOTSUP; /* RSSI reporting during RX: not modelled */
	}

	int err = start_of(n, rx->start_time, ONRP_PHY_OP_RX, &start);
	int ix = err ? -1 : sim_op_alloc(n);

	if (err || ix < 0) {
		return err ? err : -ENOMEM;
	}

	struct sim_op *o = &n->ops[ix];

	memset(o, 0, SIM_OP_CLEAR);
	o->kind = SIM_OP_RX;
	o->handle = rx->handle;
	o->carrier = rx->carrier != 0 ? rx->carrier : n->carrier;
	span_set(n, o, start, rx->duration);
	o->rx.mode = (uint8_t)rx->mode;
	o->rx.filter = rx->receiver_filter;
	o->rx.any_network = rx->any_network;
	return submit(n, ix, ONRP_PHY_OP_RX);
}

int sim_op_rssi(struct onrp_phy *phy, const struct onrp_phy_rssi *rssi)
{
	struct sim_node *n = ready_node(phy);
	uint64_t start = 0;

	if (n == NULL) {
		return -EAGAIN;
	}
	if (rssi == NULL || rssi->subslots == 0 ||
	    (rssi->interval != ONRP_PHY_RSSI_OFF && rssi->interval != ONRP_PHY_RSSI_HALF_FRAME &&
	     rssi->interval != ONRP_PHY_RSSI_FRAME)) {
		return -EINVAL;
	}

	int err = start_of(n, rssi->start_time, ONRP_PHY_OP_RSSI, &start);
	int ix = err ? -1 : sim_op_alloc(n);

	if (err || ix < 0) {
		return err ? err : -ENOMEM;
	}

	struct sim_op *o = &n->ops[ix];
	/* The interval counts slots; one value per subslot. OFF = a frame. */
	uint8_t per = rssi->interval == ONRP_PHY_RSSI_OFF ? ONRP_PHY_RSSI_FRAME : rssi->interval;

	memset(o, 0, SIM_OP_CLEAR);
	o->kind = SIM_OP_RSSI;
	o->handle = rssi->handle;
	o->carrier = rssi->carrier != 0 ? rssi->carrier : n->carrier;
	span_set(n, o, start, (uint64_t)rssi->subslots * ONRP_PHY_SUBSLOT_TICKS);
	o->rssi.subslots = rssi->subslots;
	o->rssi.per_report = (uint8_t)(2U * per);
	return submit(n, ix, ONRP_PHY_OP_RSSI);
}

int sim_op_cancel(struct onrp_phy *phy, uint32_t handle)
{
	struct sim_node *n = ready_node(phy);

	if (n == NULL) {
		return -EAGAIN;
	}
	for (int i = 0; i < SIM_MAX_OPS; i++) {
		struct sim_op *o = &n->ops[i];

		if (o->kind == SIM_OP_FREE || (handle != ONRP_PHY_HANDLE_ALL && o->handle != handle)) {
			continue;
		}
		if (n->lock.active && n->lock.op == i) {
			sim_rx_abort(n);
		}
		sim_op_finish(n, i, ONRP_PHY_ERR_CANCELED);
	}
	return 0;
}
