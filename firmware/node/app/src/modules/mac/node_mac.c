// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — see node_mac.h. The board's node (<onrp/node.h>, plan 4.5n):
 * the stack runs the radio, the MAC, the data service and the keys; the
 * hooks below come in the node's thread. Indications become log lines —
 * while it searches every beacon heard, once synced the tracked Cluster
 * Beacons, then the association, then data. The LED and the sensor app
 * follow the link (APP_EVENT_LINK_*), a pledge's join the association.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <onrp/node_zephyr.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>
#include <tybus/tybus.h>

#include "app.h"
#include "events.h"
#include "identity.h"
#include "node_data.h"
#include "node_mac.h"
#include "node_mac_store.h"
#include "pingpong.h"
#include "sensor_app.h"

LOG_MODULE_REGISTER(node_mac, CONFIG_APP_LOG_LEVEL);

static struct onrp_node node;
static struct onrp_mac_cfg cfg;
static atomic_t synced;

/* ---- The node's hooks ---------------------------------------------------------------- */

/* The caller's thread: the radio is the ping-pong tool's, or off; the
 * bench switch `mac assoc` into the PT before it runs. */
static int before_start(void *user)
{
	struct onrp_mac *pt;

	ARG_UNUSED(user);
	if (pingpong_role() != PINGPONG_IDLE || onrp_phy_power(app_phy()) != ONRP_PHY_POWER_ON) {
		return ONRP_NODE_REFUSE;
	}
	onrp_node_lock(&node);
	pt = onrp_node_pt(&node);
	if (pt != NULL) {
		(void)onrp_mac_pt_assoc_set(pt, node_mac_assoc_on());
	}
	onrp_node_unlock(&node);
	atomic_set(&synced, 0);
	return ONRP_NODE_GO;
}

static void on_link(void *user, enum onrp_node_link state)
{
	struct onrp_node_status st;

	ARG_UNUSED(user);
	if (state == ONRP_NODE_LINK_OFF) {
		tyBusPublish(APP_EVENT_LINK_OFF, NULL, 0);
		return;
	}
	if (onrp_node_status(&node, &st) != 0 || st.pledge || st.role != ONRP_NODE_ROLE_NODE) {
		return; /* the LED and the sensor app follow a member's link */
	}
	tyBusPublish(state == ONRP_NODE_LINK_UP ? APP_EVENT_LINK_UP : APP_EVENT_LINK_SEARCH, NULL,
		     0);
}

static void on_data(void *user, const struct onrp_node_msg *msg)
{
	ARG_UNUSED(user);
	node_data_on_msg(msg);
}

static void on_sent(void *user, int handle, bool delivered)
{
	ARG_UNUSED(user);
	LOG_INF("data %d to the backend: %s", handle, delivered ? "delivered" : "lost");
	sensor_app_on_sent(handle, delivered); /* the events' outbox (4.5f) */
}

/* Every MAC indication: a log line (data and PDUs at debug). */
static void on_event(void *user, const struct onrp_mac_ind *ind)
{
	char line[200];

	ARG_UNUSED(user);
	if (ind->type == ONRP_MAC_IND_SYNC) {
		atomic_set(&synced, ind->sync.event != ONRP_MAC_SYNC_LOST);
	}
	(void)onrp_mac_ind_format(ind, line, sizeof(line));
	switch (ind->type) {
	case ONRP_MAC_IND_RX_PDU:
	case ONRP_MAC_IND_TX_DONE:
	case ONRP_MAC_IND_DATA: /* node_data.c logs what they carried */
	case ONRP_MAC_IND_DATA_TX:
		LOG_DBG("%s", line);
		break;
	case ONRP_MAC_IND_BEACON:
		/* Once synced the SYNC line says it. */
		if (atomic_get(&synced)) {
			LOG_DBG("%s", line);
		} else {
			LOG_INF("%s", line);
		}
		break;
	default:
		LOG_INF("%s", line);
		break;
	}
}

/* The join (the stack's, <onrp/node_join.h>): the LED and the sensor app
 * follow it. */
static int before_join(void *user)
{
	ARG_UNUSED(user);
	tyBusPublish(APP_EVENT_JOIN_STARTED, NULL, 0);
	return ONRP_NODE_GO;
}

static void on_joined(void *user, int result)
{
	ARG_UNUSED(user);
	tyBusPublish(result == 0 ? APP_EVENT_JOINED : APP_EVENT_JOIN_ENDED, NULL, 0);
}

static const struct onrp_node_hooks hooks = {
	.before_start = before_start,
	.before_join = before_join,
	.joined = on_joined,
	.link = on_link,
	.data = on_data,
	.sent = on_sent,
	.event = on_event,
};

/* The radio switched off (`radio off`): the MAC stops. */
static void on_phy_down(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	(void)node_mac_stop();
}

static const TyBusStateTableRow table[] = {
	{NULL, APP_EVENT_PHY_DOWN, NULL, on_phy_down, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("node_mac", table, TB_ROW_COUNT(table), NULL);

/* ---- Setup, start, stop ----------------------------------------------------------------- */

int node_mac_init(onrp_phy_evt_cb_t tap)
{
	onrp_mac_cfg_defaults(&cfg);

	/* Long RD ID 0: the device's temporary one until the join server
	 * gives one (TS 103 636-4 4.2.3.2); the build's network until joined. */
	const struct onrp_node_cfg nc = {
		.role = ONRP_NODE_ROLE_NODE,
		/* A router: two instances on the radio (plan 4.5g). */
		.may_route = IS_ENABLED(CONFIG_ONRP_NODE_ROUTING) && node_mac_store_route(),
		.network_id = CONFIG_ONRP_NODE_NETWORK_ID,
		.hw_model = identity_hw_model(),
		.power_constrained = node_mac_battery(),
		.settings = &cfg,
		.endpoints = node_data_eps,
		.n_endpoints = node_data_n_eps,
		.hooks = &hooks,
	};

	tyBusSubscribe(&sub);
	(void)onrp_node_radio_tap(tap, NULL);

	int err = onrp_node_init(&node, &nc);

	if (err == 0 && node_mac_store_ignore() != 0U) {
		LOG_WRN("development: FT 0x%08x ignored ('mac ignore off')", node_mac_store_ignore());
		err = onrp_node_ignore_parent(&node, node_mac_store_ignore());
	}
	return err;
}

struct onrp_node *node_mac_node(void)
{
	return &node;
}

static int start(enum onrp_mac_role role, const struct onrp_mac_pledge_search *s, bool pledge)
{
	int err = onrp_node_role_set(&node, role == ONRP_MAC_ROLE_FT ? ONRP_NODE_ROLE_SINK
								  : ONRP_NODE_ROLE_NODE);

	if (err == 0) {
		err = pledge ? onrp_node_start_pledge(&node, s) : onrp_node_start(&node);
	}
	if (err == -ECANCELED) {
		LOG_WRN("MAC start refused: the radio is ping-pong's or off");
	} else if (err) {
		LOG_ERR("MAC start failed (%d)", err);
	}
	return err;
}

int node_mac_start(enum onrp_mac_role role)
{
	return start(role, NULL, false);
}

int node_mac_start_pledge(const struct onrp_mac_pledge_search *s)
{
	return start(ONRP_MAC_ROLE_PT, s, true);
}

bool node_mac_pledge(void)
{
	struct onrp_node_status st;

	return onrp_node_status(&node, &st) == 0 && st.running && st.pledge;
}

int node_mac_stop(void)
{
	atomic_set(&synced, 0);
	return onrp_node_stop(&node);
}

bool node_mac_running(void)
{
	struct onrp_node_status st;

	return onrp_node_status(&node, &st) == 0 && st.running;
}

bool node_mac_linked(void)
{
	struct onrp_node_status st;

	return onrp_node_status(&node, &st) == 0 && st.running && st.linked && !st.pledge &&
	       st.role == ONRP_NODE_ROLE_NODE;
}

int node_mac_status(struct onrp_mac_status *st)
{
	struct onrp_mac *m;
	int err;

	onrp_node_lock(&node);
	m = onrp_node_pt(&node) != NULL ? onrp_node_pt(&node) : onrp_node_ft(&node);
	err = onrp_mac_status_get(m, st);
	onrp_node_unlock(&node);
	return err;
}

int node_mac_cell_status(struct onrp_mac_status *st)
{
	struct onrp_mac *m;
	int err = -ENODEV;

	onrp_node_lock(&node);
	m = onrp_node_pt(&node) != NULL ? onrp_node_ft(&node) : NULL;
	if (m != NULL && m->running) {
		err = onrp_mac_status_get(m, st);
	}
	onrp_node_unlock(&node);
	return err;
}

int node_mac_cell_child(unsigned int i, struct onrp_mac_child_info *c)
{
	struct onrp_mac *m;
	int err = -ENODEV;

	onrp_node_lock(&node);
	m = onrp_node_pt(&node) != NULL ? onrp_node_ft(&node) : NULL;
	if (m != NULL && m->running) {
		err = onrp_mac_child_get(m, i, c);
	}
	onrp_node_unlock(&node);
	return err;
}

struct onrp_mac_cfg *node_mac_cfg(void)
{
	return &cfg;
}

bool node_mac_battery(void)
{
	uint8_t p = node_mac_store_power();

	return p == NODE_MAC_POWER_BATTERY ||
	       (p == NODE_MAC_POWER_DEFAULT && IS_ENABLED(CONFIG_ONRP_NODE_BATTERY));
}

int node_mac_cfg_apply(const char **why)
{
	return onrp_node_settings_set(&node, &cfg, why);
}
