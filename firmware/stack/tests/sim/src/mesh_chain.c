// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The chain gateway - R1 - R2 - leaves (mesh_chain.h). */

#include <zephyr/ztest.h>

#include "mesh_chain.h"
#include "scenario.h"

static void block(struct mesh_chain *c, int a, int b)
{
	onrp_sim_link_loss_set(c->w, c->m->node[a].ix, c->m->node[b].ix, ONRP_SIM_LOSS_BLOCKED);
}

void mesh_chain_init(struct mesh_chain *c, struct onrp_sim *w, uint64_t seed, int before,
		     int leaves)
{
	struct mesh *m;

	zassert_true(leaves <= CHAIN_LEAVES);
	world_init(w, seed, 0);
	m = mesh_init(w);
	m->router_idle_s = 65535;
	*c = (struct mesh_chain){.w = w, .m = m, .leaves = leaves};
	c->gw = mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	for (int i = 0; i < before; i++) {
		m->node[mesh_leaf(m, 5000, 5000, 0)].late = true;
	}
	c->r1 = mesh_capable(m, 30, 0, 0, 0);
	c->r2 = mesh_capable(m, 60, 0, 0, 0);
	c->loss = onrp_sim_link_loss(w, m->node[c->gw].ix, m->node[c->r2].ix);
	block(c, c->gw, c->r2);
	for (int i = 0; i < leaves; i++) {
		c->leaf[i] = mesh_leaf(m, 90, 4 * i, 0);
		block(c, c->gw, c->leaf[i]);
		block(c, c->r1, c->leaf[i]);
	}
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(w, m->node[i].ix, 777U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
}

void mesh_chain_up(struct mesh_chain *c)
{
	int up = 0;

	mesh_start(c->m);
	for (int s = 0; s < 900 && up < c->leaves; s += 10) {
		mesh_run(c->m, 10000, 5000);
		up = 0;
		for (int i = 0; i < c->leaves; i++) {
			up += mesh_parent(c->m, c->leaf[i]) == c->r2;
		}
	}
	zassert_equal(up, c->leaves, "the leaves under R2");
	zassert_equal(mesh_parent(c->m, c->r2), c->r1, "R2 under R1");
	mesh_run(c->m, 60000, 5000);
}

void mesh_chain_reach(struct mesh_chain *c)
{
	onrp_sim_link_loss_set(c->w, c->m->node[c->gw].ix, c->m->node[c->r2].ix, c->loss);
}

void mesh_chain_gain(struct mesh_chain *c, uint8_t gain)
{
	struct onrp_mac_cfg cfg = c->m->node[c->r2].dev.pt->cfg;

	cfg.mesh.move_gain = gain;
	zassert_ok(onrp_mac_config_set(c->m->node[c->r2].dev.pt, &cfg));
}

uint32_t mesh_chain_lost(const struct mesh_chain *c)
{
	uint32_t n = 0;

	for (int i = 0; i < c->leaves; i++) {
		n += c->m->node[c->leaf[i]].dev.pt->stats.lost;
	}
	return n;
}
