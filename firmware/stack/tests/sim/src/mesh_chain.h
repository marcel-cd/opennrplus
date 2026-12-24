// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A chain that can get shorter (mesh_net.h): gateway - R1 - R2 - leaves,
 * 30 m apart, each hears only its neighbours, clocks within ±10 ppm; then
 * the gateway comes in R2's range, a better parent than R1.
 */

#ifndef ONRP_TEST_SIM_MESH_CHAIN_H_
#define ONRP_TEST_SIM_MESH_CHAIN_H_

#include <stdint.h>

#include "mesh_net.h"

#define CHAIN_LEAVES 5

struct mesh_chain {
	struct onrp_sim *w;
	struct mesh *m;
	int gw, r1, r2;          /* their indices in m->node */
	int leaf[CHAIN_LEAVES];
	int leaves;
	int16_t loss;            /* gateway - R2, in range */
};

/* The world and its nodes, not started. `before`: so many IDs left out
 * before R1's — a door's place comes from the ID (rule N1). */
void mesh_chain_init(struct mesh_chain *c, struct onrp_sim *w, uint64_t seed, int before,
		     int leaves);
/* Started and run until the chain stands, and a minute more. */
void mesh_chain_up(struct mesh_chain *c);
/* The gateway in R2's range. */
void mesh_chain_reach(struct mesh_chain *c);
/* R2 moves for `gain` less cost at the first look (mesh.move_gain). */
void mesh_chain_gain(struct mesh_chain *c, uint8_t gain);
/* The links its leaves have lost since the start. */
uint32_t mesh_chain_lost(const struct mesh_chain *c);

#endif /* ONRP_TEST_SIM_MESH_CHAIN_H_ */
