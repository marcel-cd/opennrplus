// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — see node_mac.h. The board's node (<onrp/node.h>):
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
#include <onrp/node_join.h>
#include <tybus/tybus.h>

#include "events.h"
#include "node_data.h"
#include "node_mac.h"
#include "sensor_app.h"

LOG_MODULE_REGISTER(node_mac, CONFIG_APP_LOG_LEVEL);

static struct onrp_node node;
static atomic_t synced;

/* ---- The node's hooks ---------------------------------------------------------------- */

/* The caller's thread. */
static int before_start(void *user)
{
	ARG_UNUSED(user);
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
	if (onrp_node_status(&node, &st) != 0 || st.joining || st.role != ONRP_NODE_ROLE_NODE) {
		return; /* the LED and the sensor app follow a member's link */
	}
	tyBusPublish(state == ONRP_NODE_LINK_UP ? APP_EVENT_LINK_UP : APP_EVENT_LINK_SEARCH, NULL,
		     0);
}

static void on_message(void *user, const struct onrp_node_msg *msg)
{
	ARG_UNUSED(user);
	node_data_on_msg(msg);
}

static void on_sent(void *user, int handle, bool delivered)
{
	ARG_UNUSED(user);
	LOG_INF("data %d to the backend: %s", handle, delivered ? "delivered" : "lost");
	sensor_app_on_sent(handle, delivered); /* the events' outbox */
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
	.received = on_message,
	.sent = on_sent,
	.event = on_event,
};

/* ---- Setup, start, stop ----------------------------------------------------------------- */

int node_mac_init(void)
{
	/* Long RD ID 0: the device's temporary one until the join server
	 * gives one (TS 103 636-4 4.2.3.2). A board on mains may become a
	 * router when its parent asks, one on a battery not; `mac route` on
	 * the board says otherwise (the stack's shell). */
	const struct onrp_node_cfg nc = {
		.role = ONRP_NODE_ROLE_NODE,
		.network_id = CONFIG_ONRP_NODE_NETWORK_ID, /* the build's until joined */
		.hw_model = CONFIG_ONRP_NODE_HW_MODEL,
		.power_constrained = IS_ENABLED(CONFIG_ONRP_NODE_BATTERY),
		.may_route = IS_ENABLED(CONFIG_ONRP_NODE_ROUTING) &&
			     !IS_ENABLED(CONFIG_ONRP_NODE_BATTERY),
		.endpoints = node_data_eps,
		.endpoint_count = node_data_n_eps,
		.hooks = &hooks,
	};

	return onrp_node_init(&node, &nc);
}

struct onrp_node *node_mac_node(void)
{
	return &node;
}

int node_mac_start(void)
{
	int err = onrp_node_start(&node);

	if (err == -ECANCELED) {
		LOG_WRN("start refused: the radio is a test tool's or off");
	} else if (err && err != -EALREADY) {
		LOG_ERR("start failed (%d)", err);
	}
	return err;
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

	return onrp_node_status(&node, &st) == 0 && st.running && st.linked && !st.joining &&
	       st.role == ONRP_NODE_ROLE_NODE;
}

#if defined(CONFIG_ONRP_NODE_JOIN)
bool node_mac_member(void)
{
	struct onrp_node_join_info i;

	onrp_node_join_info(&node, &i);
	return i.joined;
}

uint32_t node_mac_report_interval_s(void)
{
	struct onrp_node_join_info i;

	onrp_node_join_info(&node, &i);
	return i.report_interval_s;
}
#else
bool node_mac_member(void)
{
	return false;
}

uint32_t node_mac_report_interval_s(void)
{
	return 0U;
}
#endif
