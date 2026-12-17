// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * RSSI-1 measurement in the sim backend (TS 103 636-4 5.1.2): per
 * subslot the strongest signal on the carrier, reported every interval,
 * then OP_DONE.
 */

#include <string.h>

#include <onrp/util.h>

#include "sim_priv.h"

static void ev_rssi(struct onrp_sim *w, struct sim_node *n, uint32_t ix, uint32_t gen)
{
	struct sim_op *o = &n->ops[ix];

	if (o->kind != SIM_OP_RSSI || o->gen != gen) {
		return;
	}

	struct onrp_phy_evt e;
	uint32_t cnt = ONRP_MIN((uint32_t)o->rssi.per_report, o->rssi.subslots - o->rssi.done);
	uint64_t s0 = o->start + (uint64_t)o->rssi.done * ONRP_PHY_SUBSLOT_TICKS;

	memset(&e, 0, sizeof(e));
	e.type = ONRP_PHY_EVT_RSSI;
	e.handle = o->handle;
	e.time = sim_now_local(n);
	e.rssi.start_time = sim_local(n, s0);
	e.rssi.carrier = o->carrier;
	e.rssi.n = (uint8_t)cnt;
	for (uint32_t i = 0; i < cnt; i++) {
		uint64_t a = s0 + (uint64_t)i * ONRP_PHY_SUBSLOT_TICKS;
		/* The strongest signal of the subslot, whole dBm, rounded
		 * down (step 3: the highest of its symbols). */
		int32_t q1 = sim_energy_q1(w, n->ix, o->carrier, a, a + ONRP_PHY_SUBSLOT_TICKS);
		int32_t dbm = q1 >= 0 ? q1 / 2 : -((-q1 + 1) / 2);

		e.rssi.subslot[i] = (int8_t)ONRP_CLAMP(dbm, -140, -1);
	}
	o->rssi.done += cnt;
	sim_deliver(n, &e);
	if (o->kind != SIM_OP_RSSI || o->gen != gen) {
		return; /* cancelled from the callback */
	}
	if (o->rssi.done >= o->rssi.subslots) {
		sim_op_finish(n, (int)ix, ONRP_PHY_OK);
		return;
	}
	/* The next report when its subslots are over. */
	cnt = ONRP_MIN((uint32_t)o->rssi.per_report, o->rssi.subslots - o->rssi.done);
	sim_sched(w, o->start + (uint64_t)(o->rssi.done + cnt) * ONRP_PHY_SUBSLOT_TICKS, ev_rssi,
		  n, ix, gen);
}

void sim_rssi_start(struct sim_node *n, int ix)
{
	struct sim_op *o = &n->ops[ix];
	uint32_t cnt = ONRP_MIN((uint32_t)o->rssi.per_report, o->rssi.subslots);

	sim_sched(n->w, o->start + (uint64_t)cnt * ONRP_PHY_SUBSLOT_TICKS, ev_rssi, n,
		  (uint32_t)ix, o->gen);
}
