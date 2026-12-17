// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Receptions in the sim backend: a listening radio locks onto the first
 * transmission it can detect whose STF falls into its window; the
 * header is judged SIM_PCC_TICKS after the STF (filters, the HARQ
 * responder in sim_harq.c), the payload at the packet's end.
 */

#include <string.h>

#include <onrp/util.h>

#include "sim_priv.h"

static bool transmitting(const struct sim_node *r)
{
	for (int i = 0; i < SIM_MAX_OPS; i++) {
		if (r->ops[i].kind == SIM_OP_TX && r->ops[i].active) {
			return true;
		}
	}
	return false;
}

void sim_rx_abort(struct sim_node *r)
{
	r->lock.active = false;
}

static bool locked_on(const struct sim_node *r, uint16_t slot, uint32_t id)
{
	return r->lock.active && r->lock.tx == slot && r->lock.tx_id == id;
}

/* The RX op of the lock has to end now if its window is over. */
static void finish_if_closing(struct sim_node *r, uint8_t op, uint32_t gen, bool now)
{
	struct sim_op *o = &r->ops[op];

	if (o->kind == SIM_OP_RX && o->gen == gen && (now || o->closing)) {
		sim_op_finish(r, op, ONRP_PHY_OK);
	}
}

/* Times in r's own clock: when it reports, where it saw the STF. */
static void rx_evt_init(struct onrp_phy_evt *e, enum onrp_phy_evt_type type, uint32_t handle,
			const struct sim_node *r, const struct sim_tx *t, const struct sim_quality *q)
{
	memset(e, 0, offsetof(struct onrp_phy_evt, rx) + offsetof(struct onrp_phy_rx_info, data));
	e->type = type;
	e->handle = handle;
	e->time = sim_now_local(r);
	e->rx.stf_time = sim_local(r, t->start);
	e->rx.rssi_2 = q->rssi_q1;
	e->rx.snr = q->snr_q2;
}

/* ---- Header and payload ----------------------------------------------------------- */

static void ev_end(struct onrp_sim *w, struct sim_node *r, uint32_t slot, uint32_t id);

static void ev_pcc(struct onrp_sim *w, struct sim_node *r, uint32_t slot, uint32_t id)
{
	if (!locked_on(r, (uint16_t)slot, id)) {
		return;
	}

	const struct sim_tx *t = sim_medium_get(w, (uint16_t)slot, id);
	struct sim_op *o = &r->ops[r->lock.op];
	uint8_t op = r->lock.op;
	uint32_t gen = r->lock.op_gen;
	struct sim_quality q;
	struct onrp_phy_plcf h;

	if (t == NULL) {
		sim_rx_abort(r);
		finish_if_closing(r, op, gen, false);
		return;
	}
	sim_quality(w, t, r->ix, t->start, t->start + SIM_PCC_TICKS, &q);
	if (!sim_header_ok(&q) || onrp_phy_plcf_unpack(t->plcf_type, t->plcf, &h) != 0) {
		struct onrp_phy_evt e;

		/* 5.5.2 step 1: an undecodable header gets no feedback. */
		rx_evt_init(&e, ONRP_PHY_EVT_RX_ERR, o->handle, r, t, &q);
		e.rx_err = ONRP_PHY_RX_ERR_HEADER;
		sim_rx_abort(r);
		sim_deliver(r, &e);
		finish_if_closing(r, op, gen, false);
		return;
	}
	/* What the radio drops silently: another network (Short Network ID,
	 * 4.2.3.1; unless any_network), another receiver, and — like the
	 * nrf91 modem — format 000 in continuous RX. */
	if ((!o->rx.any_network && h.short_network_id != (r->network_id & 0xFFU)) ||
	    (o->rx.filter != 0 && h.type == ONRP_PHY_PLCF_TYPE_2 &&
	     h.receiver_id != o->rx.filter && h.receiver_id != ONRP_PHY_SHORT_ID_BROADCAST) ||
	    (o->rx.mode == ONRP_PHY_RX_CONTINUOUS && h.type == ONRP_PHY_PLCF_TYPE_2 &&
	     h.format == ONRP_PHY_FMT_HARQ)) {
		sim_rx_abort(r);
		finish_if_closing(r, op, gen, false);
		return;
	}
	sim_harq_respond(r, t, &h, &q);
	sim_sched(w, t->end, ev_end, r, slot, id);
}

static void ev_end(struct onrp_sim *w, struct sim_node *r, uint32_t slot, uint32_t id)
{
	if (!locked_on(r, (uint16_t)slot, id)) {
		return;
	}

	const struct sim_tx *t = sim_medium_get(w, (uint16_t)slot, id);
	uint8_t op = r->lock.op;
	uint32_t gen = r->lock.op_gen;
	uint8_t mode = r->ops[op].rx.mode;
	struct sim_quality q;
	struct onrp_phy_plcf h;
	struct onrp_phy_evt e;

	sim_rx_abort(r);
	if (t == NULL || onrp_phy_plcf_unpack(t->plcf_type, t->plcf, &h) != 0) {
		finish_if_closing(r, op, gen, false);
		return;
	}
	sim_quality(w, t, r->ix, t->start, t->end, &q);

	bool ok = sim_payload_ok(&q, h.mcs) && !t->corrupt;

	rx_evt_init(&e, ok ? ONRP_PHY_EVT_RX : ONRP_PHY_EVT_RX_ERR, r->ops[op].handle, r, t, &q);
	e.rx.plcf = h;
	if (w->air != NULL) {
		const struct onrp_sim_air a = {
			.kind = ok ? ONRP_SIM_AIR_RX : ONRP_SIM_AIR_RX_ERR, .node = r->ix,
			.peer = t->node, .plcf_type = t->plcf_type, .carrier = t->carrier,
			.len = t->len, .start = t->start, .end = t->end,
			.rssi_q1 = (int16_t)e.rx.rssi_2,
		};

		w->air(w->air_user, &a);
	}
	if (ok) {
		e.rx.len = (uint16_t)ONRP_MIN((size_t)t->len, sizeof(e.rx.data));
		e.rx.truncated = t->len > e.rx.len;
		memcpy(e.rx.data, t->data, e.rx.len);
		sim_harq_ack(r, t->id);
	} else {
		e.rx_err = ONRP_PHY_RX_ERR_PAYLOAD;
	}
	sim_deliver(r, &e);
	/* Single-shot stops after a good packet, semi-continuous after a
	 * good unicast to us (onrp/phy/ops.h). */
	finish_if_closing(r, op, gen,
			  ok && (mode == ONRP_PHY_RX_SINGLE_SHOT ||
				 (mode == ONRP_PHY_RX_SEMICONTINUOUS && h.receiver_id == r->short_id)));
}

void sim_rx_offer(struct onrp_sim *w, struct sim_node *r, uint16_t slot)
{
	const struct sim_tx *t = &w->tx[slot];

	if (!r->inited || r->power != ONRP_PHY_POWER_ON || r->lock.active || transmitting(r)) {
		return;
	}
	/* onrp_sim_unicast_block(), onrp_sim_beacon_block(): not there for
	 * this receiver. */
	if (t->plcf_type == ONRP_PHY_PLCF_TYPE_2 && (r->deaf_t2 >> t->node & 1U) != 0U) {
		return;
	}
	if (t->plcf_type == ONRP_PHY_PLCF_TYPE_1 && (r->deaf_t1 >> t->node & 1U) != 0U) {
		return;
	}
	for (int i = 0; i < SIM_MAX_OPS; i++) {
		const struct sim_op *o = &r->ops[i];

		if (o->kind != SIM_OP_RX || !o->active || o->closing || o->carrier != t->carrier ||
		    t->start < o->start || t->start >= o->end) {
			continue;
		}

		int32_t p = sim_power_at_q1(w, t, r->ix);

		/* Below the detection threshold the packet is not there. */
		if (p == INT16_MIN || !sim_detectable((int16_t)(2 * (p - w->cfg.noise_dbm_q1)))) {
			return;
		}
		r->lock = (struct sim_rx_lock){
			.active = true, .op = (uint8_t)i, .op_gen = o->gen, .tx = slot, .tx_id = t->id,
		};
		sim_sched(w, t->start + SIM_PCC_TICKS, ev_pcc, r, slot, t->id);
		return;
	}
}
