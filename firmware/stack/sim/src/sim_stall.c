// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A node's event thread held up (tests; plan 7.1c, the bench's stall): for
 * a while its radio's events wait, as when a flash erase holds the thread
 * that runs the MAC. The radio goes on (its operations, the HARQ
 * responder); a backend's queue holds `cap` events, the others are
 * dropped — or, keep_done, every OP_DONE is kept (the port's contract:
 * every operation ends in one OP_DONE, <onrp/phy/port.h>). Then they come,
 * in order, at the end of the stall.
 */

#include <string.h>

#include "sim_priv.h"

static void deliver_held(struct onrp_sim *w, struct sim_node *n, uint32_t a, uint32_t b)
{
	struct sim_stall *s = &w->stall;
	uint8_t k = s->n;

	(void)n;
	(void)a;
	(void)b;
	s->until = 0;
	s->n = 0;
	s->queued = 0;
	for (uint8_t i = 0; i < k; i++) {
		sim_deliver(&w->node[s->node], &s->ev[i]);
	}
}

void onrp_sim_node_stall(struct onrp_sim *w, int node, uint32_t ms, uint8_t cap, bool keep_done)
{
	struct sim_stall *s = &w->stall;

	if (node < 0 || node >= w->n_nodes || s->until != 0U) {
		return;
	}
	s->node = (uint8_t)node;
	s->until = w->now + ONRP_PHY_MS_TO_TICKS(ms);
	s->cap = cap < SIM_STALL_MAX ? cap : SIM_STALL_MAX;
	s->keep_done = keep_done;
	s->n = 0;
	s->queued = 0;
	sim_sched(w, s->until, deliver_held, NULL, 0, 0);
}

bool sim_stall_hold(struct sim_node *n, const struct onrp_phy_evt *e)
{
	struct sim_stall *s = &n->w->stall;
	bool done = e->type == ONRP_PHY_EVT_OP_DONE;

	if (s->until == 0U || n->ix != s->node || n->w->now >= s->until) {
		return false;
	}
	/* The queue holds cap; an OP_DONE past it goes aside, if kept. */
	if (s->n < SIM_STALL_MAX && (s->queued < s->cap || (done && s->keep_done))) {
		s->queued += s->queued < s->cap;
		s->ev[s->n++] = *e;
		return true;
	}
	s->dropped++;
	s->dropped_done += done;
	return true;
}

uint32_t onrp_sim_stall_dropped(const struct onrp_sim *w, uint32_t *op_done)
{
	if (op_done != NULL) {
		*op_done = w->stall.dropped_done;
	}
	return w->stall.dropped;
}
