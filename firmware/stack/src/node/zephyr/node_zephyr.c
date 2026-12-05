// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node on Zephyr (plan 4.5n-2, <onrp/node_zephyr.h>): the radio, the
 * MAC instances on ports of the MAC's Zephyr shell under one lock, the
 * node's thread for its hooks.
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/mac/zephyr.h>
#include <onrp/node_id.h>
#include <onrp/node_zephyr.h>
#include <onrp/phy/nrf91.h>

#include "node_zephyr_priv.h"

LOG_MODULE_REGISTER(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

/* The carrier the radio comes up on when no channel is set: in band 1,
 * the one a scan covers (radio.channel 0, doc/stack/mac.org); each
 * operation names its own (impl.). */
#define START_CARRIER 1677U

static struct onrp_node *node;
static struct k_mutex lock;
static struct onrp_mac_zephyr_port port;
static onrp_phy_evt_cb_t tap;
static void *tap_user;
static atomic_t drops;

K_MSGQ_DEFINE(evtq, sizeof(struct onrp_node_evt), CONFIG_ONRP_NODE_EVT_QUEUE_LEN, 4);

static void thread_main(void *a, void *b, void *c)
{
	static struct onrp_node_evt e;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		if (k_msgq_get(&evtq, &e, K_FOREVER) == 0) {
			onrp_node_evt_run(node, &e);
		}
	}
}

K_THREAD_DEFINE(onrp_node_thread, CONFIG_ONRP_NODE_THREAD_STACK_SIZE, thread_main, NULL, NULL,
		NULL, CONFIG_ONRP_NODE_THREAD_PRIORITY, 0, 0);

/* The radio's context (or a caller's): to the node's thread. The event
 * hook leaves room for the app's own. */
static void post(void *ctx, const struct onrp_node_evt *e)
{
	ARG_UNUSED(ctx);
	if ((e->type == ONRP_NODE_EVT_MAC && k_msgq_num_free_get(&evtq) < 2U) ||
	    k_msgq_put(&evtq, e, K_NO_WAIT) != 0) {
		if (atomic_inc(&drops) % 100 == 0) {
			LOG_WRN("node thread behind: %u events dropped",
				(unsigned int)atomic_get(&drops));
		}
	}
}

static void lock_fn(void *ctx)
{
	ARG_UNUSED(ctx);
	k_mutex_lock(&lock, K_FOREVER);
}

static void unlock_fn(void *ctx)
{
	ARG_UNUSED(ctx);
	k_mutex_unlock(&lock);
}

/* The radio for the role (doc/stack/mac.org): an FT immediate, a PT
 * standby with LBT for its random access; set while it is idle. */
static enum onrp_phy_profile profile_of(enum onrp_node_role role)
{
	return role == ONRP_NODE_SINK ? ONRP_PHY_PROFILE_IMMEDIATE : ONRP_PHY_PROFILE_STANDBY_LBT;
}

static void starting(void *ctx, enum onrp_node_role role)
{
	ARG_UNUSED(ctx);

	int err = onrp_phy_profile_set(onrp_phy_nrf91(), profile_of(role));

	if (err) {
		LOG_WRN("radio profile for the %s: %d", role == ONRP_NODE_SINK ? "sink" : "member",
			err);
	}
}

/* A port's indication, its lock held. */
static void indicate(struct onrp_mac_zephyr_port *p, const struct onrp_mac_ind *ind, void *user)
{
	onrp_node_mac_ind(user, p->mac, ind);
}

static int attach(void *ctx, int slot, struct onrp_mac *mac, struct onrp_phy *phy,
		  enum onrp_mac_role role, uint32_t long_id, const struct onrp_mac_cfg *cfg)
{
	const struct onrp_mac_zephyr_cfg zc = {.role = role, .long_id = long_id, .mac_cfg = cfg};

	if (slot != 0) {
		return -ENOTSUP; /* two instances: the multiplexer (plan 4.5g) */
	}
	return onrp_mac_zephyr_port_init(&port, mac, &lock, phy, &zc, indicate, ctx);
}

/* The radio's event thread. */
static void phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	ARG_UNUSED(user);
	if (tap != NULL) {
		tap(phy, evt, tap_user);
	}
	onrp_mac_zephyr_port_phy_evt(phy, evt, &port);
}

int onrp_node_init(struct onrp_node *n, const struct onrp_node_cfg *cfg)
{
	struct onrp_phy *radio = onrp_phy_nrf91();
	struct onrp_node_cfg c;
	int err;

	if (node != NULL) {
		return -EALREADY;
	}
	if (n == NULL || cfg == NULL || (cfg->role == ONRP_NODE_SINK && cfg->network_id == 0U)) {
		return -EINVAL;
	}
	if (cfg->may_route) {
		return -ENOTSUP;
	}
	k_mutex_init(&lock);
#if defined(CONFIG_ONRP_NODE_JOIN)
	(void)node_id_init(); /* its EUI-64 first: the temporary Long RD ID */
#endif
	c = *cfg;
	if (c.long_id == 0U) {
		c.long_id = onrp_node_id_temp_long_id(); /* until the join server gives one */
	}
	if (c.network_id == 0U) {
		c.network_id = ONRP_NODE_NETWORK_NONE; /* until it joins */
	}

	const struct onrp_node_env env = {
		.radio = radio,
		.attach = attach,
		.post = post,
		.lock = lock_fn,
		.unlock = unlock_fn,
		.kept = node_zephyr_store_save,
		.starting = starting,
		.ctx = n,
	};

	err = onrp_node_init_env(n, &c, &env);
	if (err) {
		return err;
	}
	node = n;
	node_zephyr_store_load(n);

	const struct onrp_phy_cfg pc = {
		.network_id = c.network_id,
		.carrier = n->settings.radio.channel != 0 ? n->settings.radio.channel
							   : START_CARRIER,
		.profile = profile_of(cfg->role),
	};

	err = onrp_phy_init(radio, &pc, phy_evt, NULL);
	if (err) {
		LOG_ERR("radio failed to start (%d)", err);
		return err;
	}
#if defined(CONFIG_ONRP_NODE_JOIN)
	(void)node_join_init(n); /* a member: its stored IDs */
#endif
	return 0;
}

struct onrp_phy *onrp_node_radio_tap(onrp_phy_evt_cb_t cb, void *user)
{
	tap_user = user;
	tap = cb;
	return onrp_phy_nrf91();
}

uint32_t onrp_node_zephyr_drops(void)
{
	return (uint32_t)atomic_get(&drops);
}
