// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Node clocks: every radio (and the MAC on it) lives in its own time,
 * offset and drifting against the world's (the event queue's):
 *
 *   local = offset + world + floor(world × ppb / 1e9)
 *
 * Integer only and monotonic, so a run stays a function of the seed.
 * The backend converts at its edges: requests come in local time and
 * are queued in world time, events go out with local times.
 */

#include <errno.h>

#include "sim_priv.h"

#define PPB 1000000000LL

/* floor(a × b / PPB) for a >= 0 without overflow (|b| <= 1e6). */
static int64_t scale(uint64_t a, int32_t b)
{
	int64_t q = (int64_t)(a / PPB);
	int64_t r = (int64_t)(a % PPB);
	int64_t p = r * b; /* |p| < 1e15 */
	int64_t f = p / PPB;

	if (p < 0 && f * PPB != p) {
		f--; /* round towards -inf, so the clock stays monotonic */
	}
	return q * b + f;
}

uint64_t sim_local(const struct sim_node *n, uint64_t world)
{
	return n->clk_off + world + (uint64_t)scale(world, n->clk_ppb);
}

uint64_t sim_world(const struct sim_node *n, uint64_t local)
{
	if (local <= n->clk_off) {
		return 0;
	}

	uint64_t x = local - n->clk_off;

	if (n->clk_ppb == 0) {
		return x;
	}

	/* x × 1e9 / (1e9 + ppb), split so nothing overflows, then step to
	 * the earliest world time whose local time reaches `local`. */
	uint64_t den = (uint64_t)(PPB + n->clk_ppb);
	uint64_t g = (x / den) * (uint64_t)PPB + ((x % den) * (uint64_t)PPB) / den;

	while (sim_local(n, g) < local) {
		g++;
	}
	while (g > 0 && sim_local(n, g - 1) >= local) {
		g--;
	}
	return g;
}

uint64_t sim_now_local(const struct sim_node *n)
{
	return sim_local(n, n->w->now);
}

/* ---- API ----------------------------------------------------------------------- */

int onrp_sim_node_clock_set(struct onrp_sim *w, int node, uint64_t offset, int32_t ppb)
{
	if (node < 0 || node >= w->n_nodes || ppb < -ONRP_SIM_CLOCK_PPB_MAX ||
	    ppb > ONRP_SIM_CLOCK_PPB_MAX) {
		return -EINVAL;
	}
	w->node[node].clk_off = offset;
	w->node[node].clk_ppb = ppb;
	return 0;
}

uint64_t onrp_sim_local_time(const struct onrp_sim *w, int node, uint64_t world)
{
	return (node >= 0 && node < w->n_nodes) ? sim_local(&w->node[node], world) : world;
}

uint64_t onrp_sim_global_time(const struct onrp_sim *w, int node, uint64_t local)
{
	return (node >= 0 && node < w->n_nodes) ? sim_world(&w->node[node], local) : local;
}
