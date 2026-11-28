// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_mac — see gw_mac.h. The MAC core runs in its Zephyr shell
 * (onrp/mac/zephyr.h): PHY events in the PHY event thread, timers on the
 * system work queue. Start / stop follow tybus (the tybus thread):
 * LINK_EVENT_NET_CFG (`!F`) and APP_EVENT_PHY_UP. A child that joins or
 * leaves (ONRP_MAC_IND_ASSOC; also when it is forgotten after
 * keepalive.forget_after UL periods, 4.2f) is queued in the PHY event
 * thread and reported to the host as an `E` frame from the tybus thread
 * (doc/gateway/host-link.md) — link_send() blocks, the radio thread
 * must not. Data from children is logged (4.2f; `M` frames: 4.3).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <onrp/mac/msg.h>
#include <onrp/mac/zephyr.h>
#include <tybus/tybus.h>

#include "events.h"
#include "gw_mac.h"
#include "link.h"

LOG_MODULE_REGISTER(gw_mac, CONFIG_APP_LOG_LEVEL);

static struct onrp_mac_zephyr z;
static struct onrp_mac_cfg cfg;
static struct onrp_phy *mac_phy;
static atomic_t running;
static bool phy_up;
/* What the running FT was started with (`!F` fields it uses). */
static uint32_t run_network_id, run_sink;
static uint16_t run_channel;
static uint8_t run_keys[2 * LINK_KEY_LEN];

struct child_evt {
	uint8_t ev;           /* enum link_child_event */
	uint32_t long_id;
};

K_MSGQ_DEFINE(child_q, sizeof(struct child_evt), 8, 4);
TB_EVENT_NAME(GWMAC, CHILD);

/* PHY event thread, MAC lock held: queue it, the tybus thread sends it. */
static void child_queue(const struct onrp_mac_assoc_ind *a)
{
	struct child_evt e = {.long_id = a->peer_long_id};

	if (a->event == ONRP_MAC_ASSOC_ACCEPTED) {
		e.ev = LINK_CHILD_JOINED;
	} else if (a->event == ONRP_MAC_ASSOC_RELEASED || a->event == ONRP_MAC_ASSOC_LOST) {
		e.ev = LINK_CHILD_LOST;
	} else {
		return;
	}
	if (k_msgq_put(&child_q, &e, K_NO_WAIT) == 0) {
		(void)tyBusPublish(GWMAC_EVENT_CHILD, NULL, 0);
	}
}

/* tybus thread: `E` for children the host knows (fleet table: EUI-64). */
static void on_child(const TyBusEvent *ev)
{
	struct child_evt e;
	struct onrp_mac_status st;

	ARG_UNUSED(ev);
	while (k_msgq_get(&child_q, &e, K_NO_WAIT) == 0) {
		uint8_t eui[LINK_EUI64_LEN];

		if (!link_fleet_eui_for(e.long_id, eui)) {
			LOG_INF("child 0x%08x not in the fleet table: no E frame", e.long_id);
			continue;
		}
		(void)link_child_event((enum link_child_event)e.ev, eui, e.long_id);
	}
	if (onrp_mac_zephyr_status(&z, &st) == 0) {
		link_children_set(st.children);
	}
}

/* Under the shell's lock (PHY event thread or work queue). */
static void on_ind(struct onrp_mac_zephyr *zz, const struct onrp_mac_ind *ind, void *user)
{
	char line[200];

	ARG_UNUSED(zz);
	ARG_UNUSED(user);
	(void)onrp_mac_ind_format(ind, line, sizeof(line));
	if (ind->type == ONRP_MAC_IND_ASSOC) {
		child_queue(&ind->assoc);
	}
	/* TODO(4.3): uplink SDUs (ONRP_MAC_IND_DATA) to the host as `M`
	 * frames, with the DLC / CVG headers; logged until then. */
	if (ind->type == ONRP_MAC_IND_TX_DONE && ind->tx.result == 0) {
		LOG_DBG("%s", line); /* one per beacon: `mac status` counts them */
	} else {
		LOG_INF("%s", line);
	}
}

static void ft_stop(void)
{
	if (atomic_get(&running)) {
		(void)onrp_mac_zephyr_stop(&z);
		atomic_set(&running, 0);
		tyBusPublish(APP_EVENT_MAC_DOWN, NULL, 0);
		link_children_set(0);
	}
}

/* MAC security mode 1 keys (S1) from `!F`, pre-shared until CoJP (4.3). */
static int keys_apply(const struct link_net_cfg *c)
{
	struct onrp_mac *m = onrp_mac_zephyr_lock(&z);
	int err = onrp_mac_keys_set(m, c->key_cipher, c->key_integrity);

	onrp_mac_zephyr_unlock(&z);
	memcpy(run_keys, c->key_cipher, LINK_KEY_LEN);
	memcpy(&run_keys[LINK_KEY_LEN], c->key_integrity, LINK_KEY_LEN);
	return err;
}

static bool keys_same(const struct link_net_cfg *c)
{
	return memcmp(run_keys, c->key_cipher, LINK_KEY_LEN) == 0 &&
	       memcmp(&run_keys[LINK_KEY_LEN], c->key_integrity, LINK_KEY_LEN) == 0;
}

/* Follow the host's `!F` (tybus thread). */
static void apply_net_cfg(void)
{
	struct link_net_cfg c;
	bool usable = link_net_cfg_get(&c);

	if (!phy_up) {
		return; /* APP_EVENT_PHY_UP comes back here */
	}
	if (atomic_get(&running) && usable && c.network_id == run_network_id &&
	    c.sink_long_rd_id == run_sink && c.channel == run_channel) {
		if (!keys_same(&c)) {
			/* New keys only: the running FT takes them. */
			LOG_INF("MAC keys from `!F` replaced (%d)", keys_apply(&c));
		}
		return; /* idempotent */
	}
	ft_stop();
	if (!usable) {
		LOG_INF("MAC down: no complete network configuration (`!F`)");
		return;
	}

	/* TS 103 636-4 4.2.3.1: the network's ID for every operation. */
	int err = onrp_phy_network_id_set(mac_phy, c.network_id);

	if (err == 0) {
		cfg.radio.channel = c.channel; /* 0 = scan band 1 */
		err = onrp_mac_zephyr_reset(&z, ONRP_MAC_ROLE_FT, c.sink_long_rd_id, &cfg);
	}
	if (err == 0) {
		err = keys_apply(&c);
	}
	if (err == 0) {
		atomic_set(&running, 1);
		err = onrp_mac_zephyr_start(&z);
	}
	if (err) {
		atomic_set(&running, 0);
		LOG_ERR("MAC FT start failed (%d): network 0x%08x, sink 0x%08x", err, c.network_id,
			c.sink_long_rd_id);
		return;
	}
	run_network_id = c.network_id;
	run_sink = c.sink_long_rd_id;
	run_channel = c.channel;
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

static const TyBusStateTableRow table[] = {
	{NULL, LINK_EVENT_NET_CFG, NULL, on_net_cfg, NULL, NULL, false},
	{NULL, APP_EVENT_PHY_UP, NULL, on_phy_up, NULL, NULL, false},
	{NULL, GWMAC_EVENT_CHILD, NULL, on_child, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("gw_mac", table, TB_ROW_COUNT(table), NULL);

int gw_mac_init(struct onrp_phy *phy)
{
	mac_phy = phy;
	onrp_mac_cfg_defaults(&cfg);

	/* Long RD ID 1 until the first `!F` (onrp_mac_zephyr_reset()). */
	const struct onrp_mac_zephyr_cfg zc = {
		.role = ONRP_MAC_ROLE_FT,
		.long_id = 1,
		.mac_cfg = &cfg,
		.indicate = on_ind,
	};

	tyBusSubscribe(&sub);
	return onrp_mac_zephyr_init(&z, phy, &zc);
}

void gw_mac_on_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	ARG_UNUSED(user);
	onrp_mac_zephyr_phy_evt(phy, evt, &z);
}

bool gw_mac_running(void)
{
	return atomic_get(&running) != 0;
}

int gw_mac_status(struct onrp_mac_status *st)
{
	return onrp_mac_zephyr_status(&z, st);
}

struct onrp_mac_cfg *gw_mac_cfg(void)
{
	return &cfg;
}

int gw_mac_child_get(unsigned int i, struct onrp_mac_child_info *c)
{
	struct onrp_mac *m = onrp_mac_zephyr_lock(&z);
	int err = onrp_mac_child_get(m, i, c);

	onrp_mac_zephyr_unlock(&z);
	return err;
}

int gw_mac_release(uint32_t long_id)
{
	if (!atomic_get(&running)) {
		return -EAGAIN;
	}

	struct onrp_mac *m = onrp_mac_zephyr_lock(&z);
	int err = onrp_mac_ft_release(m, long_id, ONRP_MAC_RELEASE_TERMINATION);

	onrp_mac_zephyr_unlock(&z);
	return err;
}

int gw_mac_send(uint32_t long_id, const uint8_t *data, size_t len, size_t *max)
{
	struct onrp_mac *m = onrp_mac_zephyr_lock(&z);
	int h = atomic_get(&running) ? onrp_mac_data_send(m, long_id, data, len) : -EAGAIN;

	*max = onrp_mac_data_max(m);
	onrp_mac_zephyr_unlock(&z);
	return h;
}

int gw_mac_cfg_apply(const char **why)
{
	int err = onrp_mac_cfg_validate(&cfg, why);

	if (err == 0 && atomic_get(&running)) {
		err = onrp_mac_zephyr_config_set(&z, &cfg);
	}
	return err;
}
