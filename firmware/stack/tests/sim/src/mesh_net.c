// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The multi-hop scenarios' nodes and their data (mesh_net.h). */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define BACKEND 0xFFFFFFFEU

static struct mesh mesh;

static const struct onrp_net_ep eps[] = {
	{ONRP_CVG_EP_APP},
};

struct mesh *mesh_init(struct onrp_sim *w)
{
	memset(&mesh, 0, sizeof(mesh));
	mesh.w = w;
	return &mesh;
}

static struct mesh_node *by_id(uint32_t long_id)
{
	for (int i = 0; i < mesh.n; i++) {
		if (mesh.node[i].long_id == long_id) {
			return &mesh.node[i];
		}
	}
	return NULL;
}

/* The gateway: a report of node rx->src. */
static void got(const struct onrp_net_rx *rx)
{
	struct mesh_node *nd = by_id(rx->src);
	uint64_t now = onrp_sim_now(mesh.w);

	if (nd == NULL) {
		return;
	}
	if (nd->got != 0 && now - nd->last_got > nd->max_gap) {
		nd->max_gap = now - nd->last_got;
	}
	nd->got++;
	nd->hops = rx->route.hop_count;
	nd->last_got = now;
}

static void on_ind(struct onrp_sim *w, int node, const struct onrp_mac_ind *ind, void *user)
{
	struct mesh_side *s = user;
	struct mesh_node *nd = s->nd;
	struct onrp_mac *mac = s->ft ? &nd->ft : &nd->pt;
	struct onrp_net_rx rx;
	struct onrp_net_tx t;
	int r;

	(void)node;
	switch (ind->type) {
	case ONRP_MAC_IND_DATA:
		r = onrp_net_on_mac_data(&nd->net, mac, &ind->data, &rx);
		nd->fwd += r == ONRP_NET_FORWARDED;
		if (r == 0 && nd->kind == MESH_GW) {
			got(&rx);
		}
		break;
	case ONRP_MAC_IND_DATA_TX:
		if (onrp_net_on_mac_tx(&nd->net, mac, &ind->data_tx, &t) == 1) {
			nd->sent_ok += t.delivered;
			nd->sent_lost += !t.delivered;
		}
		break;
	case ONRP_MAC_IND_ROUTE:
		/* Its parent's word (E1): the node starts or stops its FT. */
		if (ind->route.route) {
			zassert_ok(onrp_mac_start(&nd->ft));
		} else {
			zassert_ok(onrp_mac_stop(&nd->ft));
		}
		break;
	case ONRP_MAC_IND_ASSOC:
		if (s->ft) {
			if (nd->kind == MESH_GW &&
			    ind->assoc.event == ONRP_MAC_ASSOC_ACCEPTED) {
				onrp_net_peer_reset(&nd->net, ind->assoc.peer_long_id);
			}
		} else if (ind->assoc.event == ONRP_MAC_ASSOC_ACCEPTED) {
			nd->assoc = true;
			nd->assoc_at = onrp_sim_now(w);
		} else {
			nd->assoc = false;
		}
		break;
	default:
		break;
	}
}

static struct mesh_node *add(struct mesh *m, enum mesh_kind kind, int32_t x, int32_t y)
{
	zassert_true(m->n < MESH_MAX, "too many mesh nodes");

	struct mesh_node *nd = &m->node[m->n];

	nd->kind = kind;
	nd->ix = node_at(m->w, x, y);
	nd->long_id = kind == MESH_GW ? MESH_GW_ID : 0x00000200U + (uint32_t)m->n;
	nd->side[0] = (struct mesh_side){.nd = nd, .ft = false};
	nd->side[1] = (struct mesh_side){.nd = nd, .ft = true};
	onrp_net_init(&nd->net, nd->long_id, kind == MESH_GW, eps, ARRAY_SIZE(eps), NULL);
	onrp_net_sn_seed(&nd->net, nd->long_id);
	m->n++;
	return nd;
}

/* The MAC on `phy` (slot: its environment on the node), keyed. */
static void attach(struct mesh *m, struct mesh_node *nd, int slot, struct onrp_phy *phy,
		   bool ft, uint16_t channel)
{
	struct onrp_mac_cfg cfg = cfg_firmware(); /* MCS3, parts of 4, a door of 8 */
	struct onrp_mac *mac = ft ? &nd->ft : &nd->pt;

	cfg.radio.channel = channel;
	if (m->routers_per_parent != 0) {
		cfg.mesh.routers_per_parent = m->routers_per_parent;
	}
	if (m->router_idle_s != 0) {
		cfg.mesh.router_idle_s = m->router_idle_s;
	}

	const struct onrp_sim_mac_cfg mc = {
		.role = ft ? ONRP_MAC_ROLE_FT : ONRP_MAC_ROLE_PT,
		.long_id = nd->long_id,
		.mac_cfg = &cfg,
		.fixed = test_fixed,
		.phy = test_phy_cfg(),
		.indicate = on_ind,
		.user = &nd->side[ft ? 1 : 0],
	};

	zassert_ok(onrp_sim_mac_attach_phy(m->w, nd->ix, slot, mac, phy, &mc));
	zassert_ok(onrp_mac_keys_set(mac, test_cipher_key, test_integrity_key));
}

int mesh_gw(struct mesh *m, int32_t x, int32_t y, uint16_t cell)
{
	struct mesh_node *nd = add(m, MESH_GW, x, y);

	attach(m, nd, 0, onrp_sim_phy(m->w, nd->ix), true, cell);
	return m->n - 1;
}

int mesh_router(struct mesh *m, int32_t x, int32_t y, uint16_t up, uint16_t cell)
{
	struct mesh_node *nd = add(m, MESH_ROUTER, x, y);

	onrp_phy_mux_init(&nd->mux, onrp_sim_phy(m->w, nd->ix));
	attach(m, nd, 0, onrp_phy_mux_user(&nd->mux, 0), false, up);
	attach(m, nd, 1, onrp_phy_mux_user(&nd->mux, 1), true, cell);
	zassert_ok(onrp_mac_ft_follow(&nd->ft, &nd->pt));
	onrp_net_router_set(&nd->net, &nd->pt, &nd->ft);
	return m->n - 1;
}

int mesh_capable(struct mesh *m, int32_t x, int32_t y, uint16_t up, uint16_t cell)
{
	int i = mesh_router(m, x, y, up, cell);

	m->node[i].on_word = true;
	return i;
}

int mesh_leaf(struct mesh *m, int32_t x, int32_t y, uint16_t up)
{
	struct mesh_node *nd = add(m, MESH_LEAF, x, y);

	attach(m, nd, 0, onrp_sim_phy(m->w, nd->ix), false, up);
	return m->n - 1;
}

void mesh_start(struct mesh *m)
{
	for (int i = 0; i < m->n; i++) {
		struct mesh_node *nd = &m->node[i];

		/* A router's FT first: it chooses its channel, then its PT
		 * asks the parent with it (FT Mode); its first beacon once the
		 * PT has the parent's slot. */
		if (nd->kind != MESH_LEAF && !nd->on_word) {
			zassert_ok(onrp_mac_start(&nd->ft));
		}
		if (nd->kind != MESH_GW) {
			zassert_ok(onrp_mac_start(&nd->pt));
		}
	}
}

static void report(struct mesh_node *nd)
{
	uint8_t p[8];

	sys_put_le32(nd->long_id, p);
	sys_put_le32(nd->seq, &p[4]);
	if (onrp_net_send(&nd->net, &nd->pt, BACKEND, ONRP_CVG_EP_APP, p, sizeof(p)) > 0) {
		nd->seq++;
	}
}

void mesh_run(struct mesh *m, uint32_t ms, uint32_t every_ms)
{
	for (uint32_t t = 0; t < ms; t += every_ms) {
		onrp_sim_run_for(m->w, MS(every_ms));
		for (int i = 0; i < m->n; i++) {
			if (m->node[i].kind != MESH_GW && m->node[i].assoc) {
				report(&m->node[i]);
			}
		}
	}
}

int mesh_parent(const struct mesh *m, int i)
{
	struct onrp_mac_status st;

	if (m->node[i].kind == MESH_GW || onrp_mac_status_get(&m->node[i].pt, &st) != 0 ||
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
			const struct onrp_phy_mux_stats *x = &nd->mux.stats;

			printf("  fwd %u lost %u | radio: overlaps %u, full %u, stray %u | cell: "
			       "plan errors %u, late %u, TX errors %u",
			       (unsigned int)nd->net.stats.fwd_out,
			       (unsigned int)nd->net.stats.fwd_lost, (unsigned int)x->overlaps,
			       (unsigned int)x->full, (unsigned int)x->stray,
			       (unsigned int)nd->ft.stats.plan_err, (unsigned int)nd->ft.stats.late,
			       (unsigned int)nd->ft.stats.tx_err);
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
			nd->kind != MESH_GW ? &nd->pt : NULL,
			nd->kind != MESH_LEAF ? &nd->ft : NULL,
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
			zassert_equal(nd->mux.stats.overlaps, 0, "node %d: %u overlaps", i,
				      nd->mux.stats.overlaps);
			zassert_equal(nd->mux.stats.full + nd->mux.stats.stray, 0, "node %d", i);
		}
	}
}
