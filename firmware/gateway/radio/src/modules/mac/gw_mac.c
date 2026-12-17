// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_mac — see gw_mac.h. The radio is a node (<onrp/node.h>)
 * in the sink role: the stack brings the radio up and runs the FT, its
 * data service and what follows from them; the hooks below come in the
 * node's thread. Start / stop follow tybus (the tybus thread): the FT
 * runs once the radio is up and the host gave both the network (`!F`,
 * LINK_EVENT_NET_CFG) and its MAC configuration (`!C`, gw_mac_cfg.c) —
 * the radio has no configuration of its own to start on (rule C2). A
 * child that joins or leaves (also when it is forgotten after
 * keepalive.forget_after UL periods) goes to the host as an `E`
 * frame (gw_child.c), its data as `M` frames (gw_data.c).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/msg.h>
#include <onrp/node_zephyr.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>
#include <onrp/sink.h>
#include <tybus/tybus.h>

#include "events.h"
#include "gw_child.h"
#include "gw_data.h"
#include "gw_mac.h"
#include "gw_update.h"
#include "link.h"

LOG_MODULE_REGISTER(gw_mac, CONFIG_APP_LOG_LEVEL);

static void share(void);

static struct onrp_node node;
static atomic_t running;
static bool phy_up;
/* What the running FT was started with (`!F` fields it uses). */
static uint32_t run_network_id, run_sink;
static uint16_t run_channel;
static uint8_t run_keys[2 * LINK_KEY_LEN];

/* ---- The node's hooks (its thread) ------------------------------------------------ */

static void on_child(void *user, const struct onrp_node_child *c)
{
	ARG_UNUSED(user);
	gw_child_on_child(c);
}

static void on_message(void *user, const struct onrp_node_msg *msg)
{
	ARG_UNUSED(user);
	gw_data_on_msg(msg);
}

static void on_sent(void *user, int handle, bool delivered)
{
	ARG_UNUSED(user);
	gw_data_on_sent(handle, delivered);
}

/* Every MAC indication: a log line (one per beacon and data at debug). */
static void on_event(void *user, const struct onrp_mac_ind *ind)
{
	char line[200];

	ARG_UNUSED(user);
	(void)onrp_mac_ind_format(ind, line, sizeof(line));
	if ((ind->type == ONRP_MAC_IND_TX_DONE && ind->tx.result == 0) ||
	    ind->type == ONRP_MAC_IND_DATA || ind->type == ONRP_MAC_IND_DATA_TX) {
		LOG_DBG("%s", line);
	} else {
		LOG_INF("%s", line);
	}
}

static const struct onrp_node_hooks hooks = {
	.child = on_child,
	.received = on_message,
	.sent = on_sent,
	.event = on_event,
};

/* ---- Following the host's `!F` and `!C` (tybus thread) ---------------------------- */

static void ft_stop(void)
{
	if (atomic_get(&running)) {
		(void)onrp_node_stop(&node);
		atomic_set(&running, 0);
		tyBusPublish(APP_EVENT_MAC_DOWN, NULL, 0);
		link_children_set(0);
	}
}

/* MAC security mode 1 keys (S1): `!K`'s pairs, else `!F`'s (K2). */
static int keys_apply(const struct link_net_cfg *c)
{
	int err = gw_mac_keys_give(&node, c);

	memcpy(run_keys, c->key_cipher, LINK_KEY_LEN);
	memcpy(&run_keys[LINK_KEY_LEN], c->key_integrity, LINK_KEY_LEN);
	return err;
}

static bool keys_same(const struct link_net_cfg *c)
{
	return memcmp(run_keys, c->key_cipher, LINK_KEY_LEN) == 0 &&
	       memcmp(&run_keys[LINK_KEY_LEN], c->key_integrity, LINK_KEY_LEN) == 0;
}

static void apply_net_cfg(void)
{
	struct link_net_cfg c;
	bool usable = link_net_cfg_get(&c);
	bool have_cfg = gw_mac_cfg_get(NULL);
	const char *why = NULL;
	int err;

	if (!phy_up) {
		return; /* APP_EVENT_PHY_UP comes back here */
	}
	if (atomic_get(&running) && usable && have_cfg && c.network_id == run_network_id &&
	    c.sink_long_rd_id == run_sink && c.channel == run_channel) {
		if (!keys_same(&c)) {
			/* New keys only: the running FT takes them. */
			LOG_INF("MAC keys from `!F` replaced (%d)", keys_apply(&c));
		}
		return; /* idempotent */
	}
	ft_stop();
	if (!usable) {
		/* Also what a gateway that left its cloud sends: nothing of that
		 * network's keys stays. */
		gw_mac_keys_forget(&node);
		memset(run_keys, 0, sizeof(run_keys));
		LOG_INF("MAC down: no usable network from the host (`!F`)%s",
			have_cfg ? "" : ", no MAC configuration (`!C`)");
		return;
	}
	if (!have_cfg) {
		/* Nothing of its own to run on (C2): the host's comes first. */
		LOG_INF("MAC down: no MAC configuration from the host (`!C`): %s",
			gw_mac_cfg_missing(NULL));
		return;
	}
	/* TS 103 636-4 4.2.3.1: the network's ID for every operation; the
	 * sink's Long RD ID is ours. The host's configuration on `!F`'s
	 * channel (0 = scan band 1). */
	err = onrp_node_identity_set(&node, c.sink_long_rd_id, c.network_id);
	err = err ? err : gw_mac_cfg_give(&node, c.channel, &why);
	err = err ? err : keys_apply(&c);
	err = err ? err : onrp_node_start(&node);
	if (err) {
		LOG_ERR("MAC FT start failed (%d%s%s): network 0x%08x, sink 0x%08x", err,
			why != NULL ? ", " : "", why != NULL ? why : "", c.network_id,
			c.sink_long_rd_id);
		return;
	}
	share(); /* the network's settings to every node */
	atomic_set(&running, 1);
	run_network_id = c.network_id;
	run_sink = c.sink_long_rd_id;
	run_channel = c.channel;
	gw_data_started();
	gw_update_started(); /* the update's control stays in the CDD */
	gw_mac_join_apply(); /* an open window survives the restart (J2) */
	if (c.channel != 0) {
		LOG_INF("MAC FT up: network 0x%08x, sink 0x%08x, channel %u", c.network_id,
			c.sink_long_rd_id, c.channel);
	} else {
		LOG_INF("MAC FT up: network 0x%08x, sink 0x%08x, channel by scan", c.network_id,
			c.sink_long_rd_id);
	}
	tyBusPublish(APP_EVENT_MAC_UP, NULL, 0);
}

static void on_net_cfg(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	apply_net_cfg();
}

static void on_phy_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	phy_up = true;
	apply_net_cfg();
}

void gw_mac_follow(void)
{
	apply_net_cfg();
}

static const TyBusStateTableRow table[] = {
	{NULL, LINK_EVENT_NET_CFG, NULL, on_net_cfg, NULL, NULL, false},
	{NULL, APP_EVENT_PHY_UP, NULL, on_phy_up, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("gw_mac", table, TB_ROW_COUNT(table), NULL);

int gw_mac_init(void)
{
	/* Long RD ID 1 until the first `!F` (onrp_node_identity_set()); the
	 * network's initial ID until then. No settings: the node sets itself
	 * up on the stack's own, which never run — the FT starts on the
	 * host's only (gw_mac_cfg_give(), rule C2). */
	const struct onrp_node_cfg nc = {
		.role = ONRP_NODE_ROLE_SINK,
		.long_id = 1,
		.network_id = CONFIG_ONRP_RADIO_NETWORK_ID,
		.settings = NULL,
		.endpoints = gw_data_eps,
		.endpoint_count = gw_data_n_eps,
		.hooks = &hooks,
		/* The update's first parent: the file is the host's. */
		.update_store = gw_update_init(),
	};

	tyBusSubscribe(&sub);
	onrp_airtime_standard(); /* before `!C` brings "airtime.*" keys */
	gw_diag_init();
	gw_settings_init();
	gw_mac_cfg_init();
	gw_mac_join_init();
	gw_mac_keys_init();
	gw_child_init();
	gw_data_init();
	return onrp_node_init(&node, &nc);
}

struct onrp_node *gw_mac_node(void)
{
	return &node;
}

bool gw_mac_running(void)
{
	return atomic_get(&running) != 0;
}

int gw_mac_status(struct onrp_mac_status *st)
{
	onrp_node_lock(&node);

	int err = onrp_mac_status_get(onrp_node_ft(&node), st);

	onrp_node_unlock(&node);
	return err;
}

int gw_mac_child_get(unsigned int i, struct onrp_mac_child_info *c)
{
	onrp_node_lock(&node);

	int err = onrp_mac_child_get(onrp_node_ft(&node), i, c);

	onrp_node_unlock(&node);
	return err;
}

int gw_mac_release(uint32_t long_id)
{
	struct onrp_mac *m = gw_mac_lock();
	int err;

	if (m == NULL) {
		return -EAGAIN;
	}
	err = onrp_mac_ft_release(m, long_id, ONRP_MAC_RELEASE_TERMINATION);
	gw_mac_unlock();
	return err;
}

struct onrp_mac *gw_mac_lock(void)
{
	if (!atomic_get(&running)) {
		return NULL;
	}
	onrp_node_lock(&node);
	return onrp_node_ft(&node);
}

void gw_mac_unlock(void)
{
	onrp_node_unlock(&node);
}

uint8_t gw_mac_cdd_number(uint8_t host_seq)
{
	return (uint8_t)(1U + ((uint32_t)host_seq + node.settings.version % 255U) % 255U);
}

/* The settings it runs to every node, by the configuration data (rule
 * C1), after every start and every change: on the system work queue — one
 * at a time, and not on the stack of the thread that took them. */
static void share_run(struct k_work *w)
{
	static struct onrp_mac_cfg c;
	int err;

	ARG_UNUSED(w);
	onrp_node_lock(&node);
	c = node.settings;
	onrp_node_unlock(&node);
	err = onrp_sink_settings_share(&node, &c);
	if (err == 1) {
		err = onrp_node_cdd_seq_set(&node, gw_mac_cdd_number(gw_update_host_seq()));
	}
	if (err < 0) {
		LOG_ERR("settings v%u not given to the nodes (%d)", c.version, err);
	}
}

static K_WORK_DEFINE(share_work, share_run);

static void share(void)
{
	(void)k_work_submit(&share_work);
}

int gw_mac_cfg_apply(const struct onrp_mac_cfg *c, const char **why)
{
	int err;

	if (!phy_up) {
		/* The host answers the link's first frame at once, before the
		 * modem has started: checked now, taken with the start
		 * (apply_net_cfg()). */
		return onrp_mac_cfg_validate(c, why);
	}
	err = onrp_node_settings_set(&node, c, why);
	if (err == 0 && node.running) {
		share();
	}
	return err;
}
