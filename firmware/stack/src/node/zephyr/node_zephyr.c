// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node on Zephyr (plan 4.5n-2, 4.5g; <onrp/node_zephyr.h>): the radio,
 * the MAC instances on ports of the MAC's Zephyr shell under one lock, the
 * node's thread for its hooks. A node that may route
 * (CONFIG_ONRP_NODE_ROUTING) runs its PT and its FT on the radio's
 * multiplexer (<onrp/phy/mux.h>): the node brings the radio up and hands
 * its events to the multiplexer, which gives each port its own; the
 * table's lock is irq_lock(), the modem's HARQ responder being an
 * interrupt.
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/ring_buffer.h>

#include <onrp/mac/zephyr.h>
#include <onrp/node_id.h>
#include <onrp/node_zephyr.h>
#include <onrp/node_adv.h>
#include <onrp/phy/nrf91.h>

#include "node_zephyr_priv.h"

LOG_MODULE_REGISTER(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

/* The carrier the radio comes up on when no channel is set: in band 1,
 * the one a scan covers (radio.channel 0, doc/stack/mac.org); each
 * operation names its own (impl.). */
#define START_CARRIER 1677U

static struct onrp_node *node;
static struct k_mutex lock;
static struct onrp_mac_zephyr_port port[ONRP_NODE_MACS];
/* The instances' timers: the node's own work queue (its stack the
 * stack's to size, CONFIG_ONRP_NODE_MAC_WQ_STACK_SIZE). */
K_THREAD_STACK_DEFINE(mac_wq_stack, CONFIG_ONRP_NODE_MAC_WQ_STACK_SIZE);
static struct k_work_q mac_wq;
static onrp_phy_evt_cb_t tap;
static void *tap_user;
static atomic_t drops;

K_MSGQ_DEFINE(evtq, sizeof(struct onrp_node_evt), CONFIG_ONRP_NODE_EVT_QUEUE_LEN, 4);
/* The messages of the data events in evtq, in their order (plan 4.8: a
 * message is up to ONRP_NET_SDU_MAX octets; the events stay small). post()
 * puts a message before its event, the node's thread takes it after. */
RING_BUF_DECLARE(msg_ring, CONFIG_ONRP_NODE_MSG_BYTES);
K_MUTEX_DEFINE(post_mutex); /* threads only: no interrupt posts an event */
BUILD_ASSERT(CONFIG_ONRP_NODE_MSG_BYTES >= CONFIG_ONRP_NET_SDU_MAX,
	     "CONFIG_ONRP_NODE_MSG_BYTES must hold the largest message");

static void thread_main(void *a, void *b, void *c)
{
	static struct onrp_node_evt e;
	static uint8_t msg[CONFIG_ONRP_NET_SDU_MAX];

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		if (k_msgq_get(&evtq, &e, K_FOREVER) != 0) {
			continue;
		}
		if (onrp_node_evt_has_msg(&e)) {
			(void)ring_buf_get(&msg_ring, msg, (uint32_t)e.msg.len);
			e.msg.data = msg;
		}
		onrp_node_evt_run(node, &e);
	}
}

K_THREAD_DEFINE(onrp_node_thread, CONFIG_ONRP_NODE_THREAD_STACK_SIZE, thread_main, NULL, NULL,
		NULL, CONFIG_ONRP_NODE_THREAD_PRIORITY, 0, 0);

/* The radio's context (or a caller's): to the node's thread. The event
 * hook leaves room for the app's own. */
static void post(void *ctx, const struct onrp_node_evt *e)
{
	bool ok;

	ARG_UNUSED(ctx);
	bool data = onrp_node_evt_has_msg(e); /* a message's or a CDD item's octets */

	if (e->type == ONRP_NODE_EVT_UPDATE) {
		node_upd_evt(&e->update); /* the update's own, even when the queue is full */
	}

	/* Posts come from several threads; a message and its event go in
	 * together, or neither. */
	(void)k_mutex_lock(&post_mutex, K_FOREVER);
	/* A link change always finds room: the app's view of its link (its
	 * LED, its reports) follows these few events. Every other event
	 * leaves it one place, a MAC event one more. */
	uint32_t keep = e->type == ONRP_NODE_EVT_LINK ? 0U : e->type == ONRP_NODE_EVT_MAC ? 2U : 1U;

	ok = k_msgq_num_free_get(&evtq) > keep &&
	     (!data || ring_buf_space_get(&msg_ring) >= e->msg.len);
	if (ok && data) {
		(void)ring_buf_put(&msg_ring, e->msg.data, (uint32_t)e->msg.len);
	}
	if (ok) {
		(void)k_msgq_put(&evtq, e, K_NO_WAIT);
	}
	(void)k_mutex_unlock(&post_mutex);
	if (!ok) {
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

/* A member that may route: its PT and FT on the multiplexer. */
static bool muxed(const struct onrp_node_cfg *c)
{
	return ONRP_NODE_MACS > 1U && c->role == ONRP_NODE_ROLE_NODE && c->may_route;
}

/* The radio for the role (doc/stack/mac.org): an FT immediate — a router's
 * too, its cell answers random access in time; it keeps LBT for its PT —,
 * a PT standby with LBT for its random access; set while it is idle. */
static enum onrp_phy_profile profile_of(const struct onrp_node_cfg *c, enum onrp_node_role role)
{
	return role == ONRP_NODE_ROLE_SINK || (role == ONRP_NODE_ROLE_NODE && muxed(c))
		       ? ONRP_PHY_PROFILE_IMMEDIATE
		       : ONRP_PHY_PROFILE_STANDBY_LBT;
}

static void starting(void *ctx, enum onrp_node_role role)
{
	struct onrp_node *n = ctx;

	int err = onrp_phy_profile_set(onrp_phy_nrf91(), profile_of(&n->cfg, role));

	if (err) {
		LOG_WRN("radio profile for the %s: %d", role == ONRP_NODE_ROLE_SINK ? "sink" : "member",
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
	const struct onrp_mac_zephyr_cfg zc = {
		.role = role, .long_id = long_id, .mac_cfg = cfg, .wq = &mac_wq};

	if (slot < 0 || slot >= (int)ONRP_NODE_MACS) {
		return -ENOTSUP;
	}
	if (phy != onrp_phy_nrf91()) {
		/* A user of the multiplexer: the radio is up already (below). */
		const struct onrp_phy_cfg pc = {.carrier = START_CARRIER};
		int err = onrp_phy_init(phy, &pc, onrp_mac_zephyr_port_phy_evt, &port[slot]);

		if (err && err != -EALREADY) {
			return err;
		}
	}
	return onrp_mac_zephyr_port_init(&port[slot], mac, &lock, phy, &zc, indicate, ctx);
}

/* The radio's event thread: to the multiplexer (a router) or the port. */
static void phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	ARG_UNUSED(user);
	if (tap != NULL) {
		tap(phy, evt, tap_user);
	}
#if ONRP_NODE_MACS > 1
	if (node != NULL && muxed(&node->cfg)) {
		onrp_phy_mux_radio_evt(phy, evt, &node->mux);
		return;
	}
#endif
	onrp_mac_zephyr_port_phy_evt(phy, evt, &port[0]);
}

static unsigned int mux_lock(void)
{
	return irq_lock();
}

static void mux_unlock(unsigned int key)
{
	irq_unlock(key);
}

int onrp_node_init(struct onrp_node *n, const struct onrp_node_cfg *cfg)
{
	struct onrp_phy *radio = onrp_phy_nrf91();
	struct onrp_node_cfg c;
	int err;

	if (node != NULL) {
		return -EALREADY;
	}
	if (n == NULL || cfg == NULL || (cfg->role == ONRP_NODE_ROLE_SINK && cfg->network_id == 0U)) {
		return -EINVAL;
	}
	k_mutex_init(&lock);
	k_work_queue_init(&mac_wq);
	k_work_queue_start(&mac_wq, mac_wq_stack, K_THREAD_STACK_SIZEOF(mac_wq_stack),
			   CONFIG_ONRP_NODE_MAC_WQ_PRIORITY,
			   &(struct k_work_queue_config){.name = "onrp_mac"});
#if defined(CONFIG_ONRP_NODE_JOIN)
	(void)node_id_init(); /* its EUI-64 first: the temporary Long RD ID */
#endif
	c = *cfg;
	node_upd_cfg(&c); /* a member's vendor ID and update store */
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
		.mux_lock = mux_lock,
		.mux_unlock = mux_unlock,
		.ctx = n,
	};
	struct onrp_mac_cfg build;

	onrp_mac_cfg_defaults(&build);

	const uint16_t ch = (c.settings != NULL ? c.settings : &build)->radio.channel;
	const struct onrp_phy_cfg pc = {
		.network_id = c.network_id,
		.carrier = ch != 0 ? ch : START_CARRIER,
		.profile = profile_of(&c, c.role),
	};

	/* The radio first: a router's instances come up on its multiplexer. */
	err = onrp_phy_init(radio, &pc, phy_evt, NULL);
	if (err) {
		LOG_ERR("radio failed to start (%d)", err);
		return err;
	}
	err = onrp_node_init_env(n, &c, &env);
	if (err) {
		return err;
	}
	node = n;
	node_zephyr_store_load(n);
#if defined(CONFIG_ONRP_NODE_JOIN)
	(void)node_join_init(n); /* a member: its stored IDs */
#endif
	(void)node_upd_init(n); /* the update: confirmation, the file from before */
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
