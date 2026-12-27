// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The multi-hop scenarios' nodes and their data (mesh_net.h): each one a
 * node (<onrp/node.h>) on the simulator's environment; the hooks
 * count what happens. */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

#include <onrp/sim/node_env.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>

#include "mesh_net.h"
#include "scenario.h"

static struct mesh mesh;

static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};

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

/* The gateway: a report of node `from`. */
static void got(const struct onrp_node_msg *msg)
{
	struct mesh_node *nd = by_id(msg->from);
	uint64_t now = onrp_sim_now(mesh.w);

	if (nd == NULL) {
		return;
	}
	if (msg->len == 8U) {
		int32_t on_way = (int32_t)((now - nd->sent_at[sys_get_le32(&msg->data[4]) % 8U]) /
					   MS(1));

		nd->delay_ms = msg->delay_ms;
		nd->delay_under = MAX(nd->delay_under, on_way - msg->delay_ms);
		nd->delay_over = MAX(nd->delay_over, msg->delay_ms - on_way);
	}
	if (nd->got != 0 && now - nd->last_got > nd->max_gap) {
		nd->max_gap = now - nd->last_got;
	}
	nd->got++;
	nd->hops = msg->hops;
	nd->last_got = now;
}

static void on_data(void *user, const struct onrp_node_msg *msg)
{
	struct mesh_node *nd = user;

	if (msg->broadcast) {
		nd->all_got++; /* to all */
		nd->all_seen |= msg->len > 0 && msg->data[0] < 64U ? 1ULL << msg->data[0] : 0U;
		nd->all_hops = msg->hops;
		nd->all_from = msg->from;
	} else if (nd->kind == MESH_GW) {
		got(msg);
	} else {
		nd->dl_got++; /* a downlink */
		nd->dl_hops = msg->hops;
		nd->dl_at = onrp_sim_now(mesh.w);
		nd->dl_delay_ms = msg->delay_ms;
	}
}

static void on_sent(void *user, int handle, bool delivered)
{
	struct mesh_node *nd = user;

	(void)handle;
	nd->sent_ok += delivered;
	nd->sent_lost += !delivered;
}

static void on_link(void *user, enum onrp_node_link state)
{
	struct mesh_node *nd = user;

	nd->assoc = state == ONRP_NODE_LINK_UP;
	if (nd->assoc) {
		nd->assoc_at = onrp_sim_now(mesh.w);
	}
}

static void on_forwarded(void *user, uint32_t from, bool up)
{
	struct mesh_node *nd = user;

	(void)from;
	(void)up;
	nd->fwd++;
}

static void on_role(void *user, bool routing)
{
	((struct mesh_node *)user)->role_on += routing;
	((struct mesh_node *)user)->role_off += !routing;
}

/* The update: its progress, taking it into use, CDD items. */
static void on_update(void *user, const struct onrp_ota_evt *e)
{
	struct mesh_node *nd = user;

	nd->upd[e->type]++;
	nd->upd_why = e->why;
	if (e->type == ONRP_OTA_EVT_STARTED && nd->upd_start_at == 0U) {
		nd->upd_start_at = onrp_sim_now(mesh.w);
	} else if (e->type == ONRP_OTA_EVT_COMPLETE && nd->upd_done_at == 0U) {
		nd->upd_done_at = onrp_sim_now(mesh.w); /* the transfer's (not a restart's) */
	} else if (e->type == ONRP_OTA_EVT_FAILED && e->why == ONRP_OTA_WHY_HIGH_LOAD) {
		nd->high_load_at = onrp_sim_now(mesh.w);
	}
}

static void on_take(void *user, const struct onrp_ota_evt *e)
{
	struct mesh_node *nd = user;

	nd->upd[e->type]++;
	nd->take_at = onrp_sim_now(mesh.w);
}

static void on_cdd(void *user, uint16_t ep, const uint8_t *data, size_t len)
{
	struct mesh_node *nd = user;

	(void)ep;
	(void)data;
	(void)len;
	nd->cdd_got++;
	nd->cdd_at = onrp_sim_now(mesh.w);
}

static const struct onrp_node_hooks hooks = {
	.received = on_data,
	.sent = on_sent,
	.link = on_link,
	.forwarded = on_forwarded,
	.role = on_role,
	.update = on_update,
	.take_update = on_take,
	.config_data = on_cdd,
};

/* Node kind at (x, y): its node (role, channels) on the simulator, keyed. */
static int add(struct mesh *m, enum mesh_kind kind, int32_t x, int32_t y, uint16_t up,
	       uint16_t cell)
{
	zassert_true(m->n < MESH_MAX, "too many mesh nodes");

	struct mesh_node *nd = &m->node[m->n];
	struct onrp_mac_cfg cfg = cfg_firmware(); /* MCS3, parts of 4, a door of 8 */

	nd->kind = kind;
	nd->ix = node_at(m->w, x, y);
	nd->long_id = kind == MESH_GW ? MESH_GW_ID : 0x00000200U + (uint32_t)m->n;
	if (m->routers_per_parent != 0) {
		cfg.mesh.routers_per_parent = m->routers_per_parent;
	}
	if (m->no_beacon_channel) {
		cfg.beacon.network_channel = 0;
	}
	if (m->router_idle_s != 0) {
		cfg.mesh.router_idle_s = m->router_idle_s;
	}
	if (m->mcs != 0) {
		test_fixed.mcs = m->mcs;
	}
	if (m->tune != NULL) {
		m->tune(&cfg);
	}

	const struct onrp_node_cfg nc = {
		.role = kind == MESH_GW ? ONRP_NODE_ROLE_SINK : ONRP_NODE_ROLE_NODE,
		.may_route = kind == MESH_ROUTER,
		.long_id = nd->long_id,
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = ARRAY_SIZE(eps),
		.hooks = &hooks,
		.user = nd,
		.product_uuid = kind == MESH_GW ? NULL : m->vendor,
		.hw_model = m->hw_model,
	};
	const struct onrp_sim_node_env_cfg ec = {
		.fixed = test_fixed,
		.phy = test_phy_cfg(),
		.channels = true,
		.channel = {kind == MESH_GW ? cell : up, cell},
	};

	zassert_ok(onrp_sim_node_env(m->w, nd->ix, &nd->dev, &nc, &ec));
	zassert_ok(onrp_node_keys_set(&nd->dev, 0, test_cipher_key, test_integrity_key));
	m->n++;
	return m->n - 1;
}

int mesh_gw(struct mesh *m, int32_t x, int32_t y, uint16_t cell)
{
	return add(m, MESH_GW, x, y, 0, cell);
}

int mesh_router(struct mesh *m, int32_t x, int32_t y, uint16_t up, uint16_t cell)
{
	int i = add(m, MESH_ROUTER, x, y, up, cell);

	m->node[i].by_hand = true;
	return i;
}

int mesh_capable(struct mesh *m, int32_t x, int32_t y, uint16_t up, uint16_t cell)
{
	return add(m, MESH_ROUTER, x, y, up, cell);
}

int mesh_leaf(struct mesh *m, int32_t x, int32_t y, uint16_t up)
{
	return add(m, MESH_LEAF, x, y, up, 0);
}

void mesh_start_node(struct mesh *m, int i)
{
	struct mesh_node *nd = &m->node[i];

	/* A router set by hand: its FT first — it chooses its channel, then
	 * its PT asks the parent with it (FT Mode); its first beacon once
	 * the PT has the parent's slot. */
	if (nd->by_hand) {
		zassert_ok(onrp_mac_start(onrp_node_ft(&nd->dev)));
	}
	zassert_ok(onrp_node_start(&nd->dev));
}

void mesh_stop_node(struct mesh *m, int i)
{
	struct mesh_node *nd = &m->node[i];

	if (nd->dev.running) {
		zassert_ok(onrp_node_stop(&nd->dev));
	} else if (nd->by_hand && nd->dev.ft->running) {
		zassert_ok(onrp_mac_stop(nd->dev.ft));
	}
	nd->assoc = false;
}

void mesh_start(struct mesh *m)
{
	for (int i = 0; i < m->n; i++) {
		if (!m->node[i].late) {
			mesh_start_node(m, i);
		}
	}
}

static void report(struct mesh_node *nd)
{
	uint8_t p[8];

	sys_put_le32(nd->long_id, p);
	sys_put_le32(nd->seq, &p[4]);
	if (onrp_node_send(&nd->dev, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP,
			ONRP_NODE_QOS_0, p, sizeof(p)) > 0) {
		nd->sent_at[nd->seq % 8U] = onrp_sim_now(mesh.w);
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
