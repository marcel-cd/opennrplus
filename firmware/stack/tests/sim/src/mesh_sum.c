// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What a mesh scenario gave (mesh_net.h): each node's parent and
 * reports, the tree's shape — who routes, how deep — and rule T3's check. */

#include <stdio.h>

#include <zephyr/ztest.h>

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

int mesh_loops(const struct mesh *m)
{
	int n = 0;

	for (int i = 0; i < m->n; i++) {
		int p = i, d = 0;

		while (p >= 0 && m->node[p].kind != MESH_GW && d <= m->n) {
			p = mesh_parent(m, p);
			d++;
		}
		n += p >= 0 && m->node[p].kind != MESH_GW;
	}
	return n;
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
		if (nd->kind == MESH_ROUTER && nd->dev.ft->running) {
			struct onrp_mac_child_info ci;

			s->routers++;
			s->idle += onrp_mac_child_get(nd->dev.ft, 0, &ci) != 0;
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

int mesh_parent(const struct mesh *m, int i)
{
	struct onrp_mac_status st;

	if (m->node[i].kind == MESH_GW || onrp_mac_status_get(m->node[i].dev.pt, &st) != 0 ||
	    st.assoc != ONRP_MAC_ASSOC_DONE) {
		return -1;
	}
	for (int k = 0; k < m->n; k++) {
		if (m->node[k].long_id == st.ft_long_id) {
			return k;
		}
	}
	return -1;
}

void mesh_print(const struct mesh *m)
{
	static const char *const kind[] = {"gateway", "router", "leaf"};

	for (int i = 0; i < m->n; i++) {
		const struct mesh_node *nd = &m->node[i];

		printf("mesh %2d %-7s parent %2d (at %5.1f s)  sent %3u ok %3u lost %u  got %3u "
		       "over %u hops, longest gap %llu ms",
		       i, kind[nd->kind], mesh_parent(m, i),
		       (double)(nd->assoc_at / ONRP_PHY_TICKS_PER_MS) / 1000.0,
		       (unsigned int)nd->seq, (unsigned int)nd->sent_ok,
		       (unsigned int)nd->sent_lost, (unsigned int)nd->got, nd->hops,
		       (unsigned long long)(nd->max_gap / ONRP_PHY_TICKS_PER_MS));
		if (nd->kind == MESH_ROUTER) {
			const struct onrp_phy_mux_stats *x = &nd->dev.mux.stats;

			printf("  fwd %u lost %u | radio: overlaps %u, full %u, stray %u | cell: "
			       "plan errors %u, late %u, TX errors %u",
			       (unsigned int)nd->dev.net.stats.fwd_out,
			       (unsigned int)nd->dev.net.stats.fwd_lost, (unsigned int)x->overlaps,
			       (unsigned int)x->full, (unsigned int)x->stray,
			       (unsigned int)nd->dev.ft->stats.plan_err, (unsigned int)nd->dev.ft->stats.late,
			       (unsigned int)nd->dev.ft->stats.tx_err);
		}
		printf("\n");
	}
}

/* Rule T3: nothing collided, nothing ran late, every plan fit. */
void mesh_check(const struct mesh *m)
{
	for (int i = 0; i < m->n; i++) {
		const struct mesh_node *nd = &m->node[i];
		const struct onrp_mac *mac[2] = {
			nd->kind != MESH_GW ? nd->dev.pt : NULL,
			nd->kind != MESH_LEAF ? nd->dev.ft : NULL,
		};

		for (int k = 0; k < 2; k++) {
			if (mac[k] == NULL) {
				continue;
			}
			zassert_equal(mac[k]->stats.late, 0, "node %d %s: %u late", i,
				      k ? "FT" : "PT", mac[k]->stats.late);
			zassert_equal(mac[k]->stats.data.win_err, 0, "node %d %s: %u windows refused",
				      i, k ? "FT" : "PT", mac[k]->stats.data.win_err);
			zassert_equal(mac[k]->stats.plan_err, 0, "node %d: plan errors", i);
		}
		if (nd->kind == MESH_ROUTER) {
			zassert_equal(nd->dev.mux.stats.overlaps, 0, "node %d: %u overlaps", i,
				      nd->dev.mux.stats.overlaps);
			zassert_equal(nd->dev.mux.stats.full + nd->dev.mux.stats.stray, 0, "node %d", i);
		}
	}
}
