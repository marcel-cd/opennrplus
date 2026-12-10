// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The world: configuration, nodes, the seeded randomness, the trace
 * hash and the log hook.
 */

#include <errno.h>
#include <stdarg.h>
#include <string.h>

#include "sim_priv.h"

void onrp_sim_cfg_defaults(struct onrp_sim_cfg *c)
{
	*c = (struct onrp_sim_cfg){
		.seed = 1,
		/* -174 dBm/Hz + 10 log10(1.728 MHz) + 7 dB noise figure. */
		.noise_dbm_q1 = -2 * 105,
		.capture_db_q1 = 2 * 6,
		/* Free space at 1 m, 1.9 GHz: 20 log10(4 pi d / lambda). */
		.pl0_db_q1 = 2 * 38,
		.pl_exp_x10 = 30,
		.fading_db = 0,
	};
}

void onrp_sim_init(struct onrp_sim *w, const struct onrp_sim_cfg *cfg)
{
	memset(w, 0, sizeof(*w));
	if (cfg != NULL) {
		w->cfg = *cfg;
	} else {
		onrp_sim_cfg_defaults(&w->cfg);
	}
	w->rng = w->cfg.seed;
	/* FNV-1a offset basis. */
	w->trace_hash = 2166136261U;
}

void onrp_sim_log_set(struct onrp_sim *w, onrp_sim_log_cb_t cb, void *user)
{
	w->log = cb;
	w->log_user = user;
}

int onrp_sim_node_add(struct onrp_sim *w, const struct onrp_sim_node_cfg *nc)
{
	if (w->n_nodes >= ONRP_SIM_MAX_NODES) {
		return -ENOMEM;
	}
	if (nc != NULL && (nc->clock_ppb < -ONRP_SIM_CLOCK_PPB_MAX ||
			   nc->clock_ppb > ONRP_SIM_CLOCK_PPB_MAX)) {
		return -EINVAL;
	}

	struct sim_node *n = &w->node[w->n_nodes];

	memset(n, 0, sizeof(*n));
	n->w = w;
	n->ix = w->n_nodes;
	if (nc != NULL) {
		n->x_mm = nc->x_mm;
		n->y_mm = nc->y_mm;
		n->clk_off = nc->clock_offset;
		n->clk_ppb = nc->clock_ppb;
	}
	sim_radio_reset(n);
	if (nc != NULL && nc->caps != NULL) {
		n->caps = *nc->caps;
	}
	/* Every node draws from its own stream, so adding a node does not
	 * change what the others draw. The stream's state steps by one
	 * constant: seeds that differ by a multiple of it are one stream,
	 * shifted — two nodes then draw the same numbers for good (their
	 * random access met every time, plan 4.6). So a node's state is the
	 * mixer's output for its number, not a multiple of that constant. */
	uint64_t s = w->cfg.seed ^ (0xD1B54A32D192ED03ULL * (uint64_t)(n->ix + 1));

	n->rng = sim_rand64(&s);
	return w->n_nodes++;
}

struct onrp_phy *onrp_sim_phy(struct onrp_sim *w, int node)
{
	return (node >= 0 && node < w->n_nodes) ? &w->node[node].phy : NULL;
}

void onrp_sim_link_loss_set(struct onrp_sim *w, int a, int b, int16_t loss_q1)
{
	if (a < 0 || b < 0 || a >= ONRP_SIM_MAX_NODES || b >= ONRP_SIM_MAX_NODES) {
		return;
	}
	w->loss_q1[a][b] = loss_q1;
	w->loss_q1[b][a] = loss_q1;
	w->loss_set[a][b] = true;
	w->loss_set[b][a] = true;
}

int onrp_sim_node_move(struct onrp_sim *w, int node, int32_t x_mm, int32_t y_mm)
{
	if (w == NULL || node < 0 || node >= w->n_nodes) {
		return -EINVAL;
	}
	w->node[node].x_mm = x_mm;
	w->node[node].y_mm = y_mm;
	return 0;
}

void onrp_sim_node_radio(const struct onrp_sim *w, int node, struct onrp_sim_radio *r)
{
	*r = node >= 0 && node < w->n_nodes ? w->node[node].radio : (struct onrp_sim_radio){0};
}

void onrp_sim_air_watch(struct onrp_sim *w, onrp_sim_air_cb_t cb, void *user)
{
	w->air = cb;
	w->air_user = user;
}

static void wake(struct onrp_sim *w, struct sim_node *n, uint32_t node, uint32_t b)
{
	(void)n;
	(void)b;
	if (w->wake != NULL) {
		w->wake(w->wake_user, (int)node);
	}
}

void onrp_sim_wake_set(struct onrp_sim *w, onrp_sim_wake_cb_t cb, void *user)
{
	w->wake = cb;
	w->wake_user = user;
}

void onrp_sim_wake_at(struct onrp_sim *w, int node, uint64_t t)
{
	if (node >= 0 && node < w->n_nodes) {
		sim_sched(w, t, wake, &w->node[node], (uint32_t)node, 0U);
	}
}

/* splitmix64. */
uint64_t sim_rand64(uint64_t *state)
{
	uint64_t z = (*state += 0x9E3779B97F4A7C15ULL);

	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
	z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
	return z ^ (z >> 31);
}

void sim_trace(struct onrp_sim *w, const void *p, size_t len)
{
	const uint8_t *b = p;

	for (size_t i = 0; i < len; i++) {
		w->trace_hash = (w->trace_hash ^ b[i]) * 16777619U; /* FNV-1a */
	}
	w->trace_n++;
}

void sim_logf(struct onrp_sim *w, int node, const char *fmt, ...)
{
	if (w->log == NULL) {
		return;
	}

	va_list ap;

	va_start(ap, fmt);
	w->log(w->log_user, node, fmt, ap);
	va_end(ap);
}
