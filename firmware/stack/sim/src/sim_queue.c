// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The discrete-event queue: a binary min-heap ordered by (time, queue
 * order), and the run loop that advances the virtual clock.
 */

#include <stdbool.h>

#include "sim_priv.h"

static bool before(const struct sim_evt *a, const struct sim_evt *b)
{
	return a->t < b->t || (a->t == b->t && a->seq < b->seq);
}

static void swap(struct sim_evt *a, struct sim_evt *b)
{
	struct sim_evt t = *a;

	*a = *b;
	*b = t;
}

void sim_sched(struct onrp_sim *w, uint64_t t, sim_fn_t fn, struct sim_node *n, uint32_t a,
	       uint32_t b)
{
	if (w->n_evt >= SIM_MAX_EVENTS) {
		w->overflows++;
		return;
	}
	/* Nothing runs in the past. */
	if (t < w->now) {
		t = w->now;
	}

	uint16_t i = w->n_evt++;

	w->heap[i] = (struct sim_evt){.t = t, .seq = w->seq++, .fn = fn, .n = n, .a = a, .b = b};
	while (i > 0) {
		uint16_t p = (uint16_t)((i - 1) / 2);

		if (!before(&w->heap[i], &w->heap[p])) {
			break;
		}
		swap(&w->heap[i], &w->heap[p]);
		i = p;
	}
}

static struct sim_evt pop(struct onrp_sim *w)
{
	struct sim_evt top = w->heap[0];
	uint16_t i = 0;

	w->heap[0] = w->heap[--w->n_evt];
	for (;;) {
		uint16_t l = (uint16_t)(2 * i + 1);
		uint16_t r = (uint16_t)(l + 1);
		uint16_t m = i;

		if (l < w->n_evt && before(&w->heap[l], &w->heap[m])) {
			m = l;
		}
		if (r < w->n_evt && before(&w->heap[r], &w->heap[m])) {
			m = r;
		}
		if (m == i) {
			break;
		}
		swap(&w->heap[i], &w->heap[m]);
		i = m;
	}
	return top;
}

uint32_t onrp_sim_run_until(struct onrp_sim *w, uint64_t t)
{
	uint32_t n = 0;

	while (w->n_evt > 0 && w->heap[0].t <= t) {
		struct sim_evt e = pop(w);

		w->now = e.t;
		e.fn(w, e.n, e.a, e.b);
		n++;
	}
	if (t > w->now) {
		w->now = t;
	}
	return n;
}
