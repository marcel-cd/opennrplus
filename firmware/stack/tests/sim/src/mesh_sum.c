// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The shape of a mesh scenario's tree (mesh_net.h): who routes, how deep. */

#include <stdio.h>

#include <onrp/util.h>

#include "mesh_net.h"

static int depth_of(const struct mesh *m, int i)
{
	int d = 0;

	for (int p = i; m->node[p].kind != MESH_GW && d <= MESH_MAX; d++) {
		p = mesh_parent(m, p);
		if (p < 0) {
			return -1;
		}
	}
	return d;
}

void mesh_sum(const struct mesh *m, struct mesh_shape *s)
{
	*s = (struct mesh_shape){0};
	for (int i = 0; i < m->n; i++) {
		const struct mesh_node *nd = &m->node[i];

		if (nd->kind == MESH_GW) {
			continue;
		}

		int d = depth_of(m, i);

		if (d < 0) {
			s->orphans++;
			continue;
		}
		s->at_depth[ONRP_MIN(d, MESH_DEPTH_MAX - 1)]++;
		s->depth = ONRP_MAX(s->depth, d);
		if (nd->kind == MESH_ROUTER && nd->ft.running) {
			struct onrp_mac_child_info ci;

			s->routers++;
			s->idle += onrp_mac_child_get(&nd->ft, 0, &ci) != 0;
		}
	}
}

void mesh_sum_print(const char *what, const struct mesh_shape *s)
{
	printf("mesh %s: %u route (%u without a child), %u without a parent, depth %u (", what,
	       s->routers, s->idle, s->orphans, s->depth);
	for (int d = 1; d <= s->depth && d < MESH_DEPTH_MAX; d++) {
		printf("%s%u at %d", d > 1 ? ", " : "", s->at_depth[d], d);
	}
	printf(")\n");
}
