// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — see node_mac.h. The MAC core runs in its Zephyr shell
 * (onrp/mac/zephyr.h): PHY events in the PHY event thread, timers on
 * the system work queue. Indications become log lines; while it
 * searches every beacon heard is logged, once synced the tracked Cluster
 * Beacons (SFN, offset, drift), then the association, then data (4.2f:
 * SDUs received, sent ones delivered or given up). The MAC keys (S1)
 * are kept in RAM (node_mac_keys.c) and given to the instance at every
 * start; node_mac_store.c loads them from flash at boot.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <onrp/mac/zephyr.h>
#include <tybus/tybus.h>

#include "events.h"
#include "identity.h"
#include "join_client.h"
#include "node_data.h"
#include "node_mac.h"
#include "node_mac_priv.h"
#include "node_mac_store.h"
#include "pingpong.h"

LOG_MODULE_REGISTER(node_mac, CONFIG_APP_LOG_LEVEL);

static struct onrp_mac_zephyr z;
static struct onrp_mac_cfg cfg;
static struct onrp_phy *mac_phy;
static uint32_t long_id;
static atomic_t running;
static atomic_t synced;
static bool assoc_on = true;
static bool pledge; /* the running (or last) start was a pledge's */

/* The member's link for the LED and the sensor app (APP_EVENT_LINK_*). */
static void link_event(const struct onrp_mac_ind *ind)
{
	if (pledge || ind->type != ONRP_MAC_IND_ASSOC || ind->assoc.role != ONRP_MAC_ROLE_PT) {
		return;
	}
	tyBusPublish(ind->assoc.event == ONRP_MAC_ASSOC_ACCEPTED ? APP_EVENT_LINK_UP
								 : APP_EVENT_LINK_SEARCH,
		     NULL, 0);
}

/* Under the shell's lock, in the PHY event thread or the work queue. */
static void on_ind(struct onrp_mac_zephyr *zz, const struct onrp_mac_ind *ind, void *user)
{
	char line[200];

	ARG_UNUSED(user);
	if (ind->type == ONRP_MAC_IND_SYNC) {
		atomic_set(&synced, ind->sync.event != ONRP_MAC_SYNC_LOST);
	}
	if (ind->type == ONRP_MAC_IND_ASSOC && ind->assoc.role == ONRP_MAC_ROLE_PT) {
		/* only queued; a join that does not run ignores it */
		join_client_on_assoc(ind->assoc.event == ONRP_MAC_ASSOC_ACCEPTED);
	}
	link_event(ind);
	node_data_on_ind(&zz->mac, ind);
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

static void on_phy_down(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	(void)node_mac_stop();
}

static const TyBusStateTableRow table[] = {
	{NULL, APP_EVENT_PHY_DOWN, NULL, on_phy_down, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("node_mac", table, TB_ROW_COUNT(table), NULL);

int node_mac_init(struct onrp_phy *phy)
{
	mac_phy = phy;
	/* TS 103 636-4 4.2.3.2: until the join server gives one (identity.h). */
	long_id = identity_temp_long_id();
	onrp_mac_cfg_defaults(&cfg);
	node_data_init(long_id);

	const struct onrp_mac_zephyr_cfg zc = {
		.role = ONRP_MAC_ROLE_PT,
		.long_id = long_id,
		.mac_cfg = &cfg,
		.indicate = on_ind,
	};

	tyBusSubscribe(&sub);
	return onrp_mac_zephyr_init(&z, phy, &zc);
}

void node_mac_on_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	ARG_UNUSED(user);
	if (atomic_get(&running)) {
		onrp_mac_zephyr_phy_evt(phy, evt, &z);
	}
}

static struct onrp_mac_pledge_search search; /* its networks (5.2c) */

static int start(enum onrp_mac_role role, bool as_pledge);

int node_mac_start(enum onrp_mac_role role)
{
	return start(role, false);
}

int node_mac_start_pledge(const struct onrp_mac_pledge_search *s)
{
	search = s != NULL ? *s : (struct onrp_mac_pledge_search){0};
	return start(ONRP_MAC_ROLE_PT, true);
}

bool node_mac_pledge(void)
{
	return pledge && atomic_get(&running) != 0;
}

static int start(enum onrp_mac_role role, bool as_pledge)
{
	if (pingpong_role() != PINGPONG_IDLE) {
		return -EBUSY;
	}
	if (onrp_phy_power(mac_phy) != ONRP_PHY_POWER_ON) {
		return -EAGAIN;
	}
	if (atomic_get(&running)) {
		return -EALREADY;
	}

	/* doc/stack/mac.org, fixed choices: FT immediate, PT standby with
	 * LBT (random access from 4.2e). Set while nothing is scheduled. */
	int err = onrp_phy_profile_set(mac_phy, role == ONRP_MAC_ROLE_FT
							 ? ONRP_PHY_PROFILE_IMMEDIATE
							 : ONRP_PHY_PROFILE_STANDBY_LBT);

	if (err == 0) {
		err = onrp_mac_zephyr_reset(&z, role, long_id, &cfg);
	}
	if (err == 0) {
		struct onrp_mac *m = onrp_mac_zephyr_lock(&z);

		/* The instance is new: keys (S1), Power Const, the switch again. A
		 * pledge (4.3b) has no keys and joins without Power Const. */
		if (!as_pledge) {
			err = node_mac_keys_give(m);
		}
		(void)onrp_mac_power_constrained_set(m, node_mac_battery() && !as_pledge);
		if (role == ONRP_MAC_ROLE_PT) {
			(void)onrp_mac_pledge_set(m, as_pledge);
			(void)onrp_mac_pledge_search_set(m, &search);
			(void)onrp_mac_pt_assoc_set(m, assoc_on);
		}
		pledge = as_pledge;
		onrp_mac_zephyr_unlock(&z);
	}
	if (err == 0) {
		atomic_set(&synced, 0);
		atomic_set(&running, 1);
		err = onrp_mac_zephyr_start(&z);
		if (err) {
			atomic_set(&running, 0);
		} else if (role == ONRP_MAC_ROLE_PT && !as_pledge) {
			tyBusPublish(APP_EVENT_LINK_SEARCH, NULL, 0);
		}
	}
	if (err) {
		LOG_ERR("MAC start failed (%d)", err);
	}
	return err;
}

int node_mac_stop(void)
{
	if (!atomic_get(&running)) {
		return -EALREADY;
	}

	int err = onrp_mac_zephyr_stop(&z);

	atomic_set(&running, 0);
	atomic_set(&synced, 0);
	tyBusPublish(APP_EVENT_LINK_OFF, NULL, 0);
	return err;
}

bool node_mac_running(void)
{
	return atomic_get(&running) != 0;
}

int node_mac_status(struct onrp_mac_status *st)
{
	return onrp_mac_zephyr_status(&z, st);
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
	int err = onrp_mac_cfg_validate(&cfg, why);

	if (err == 0 && atomic_get(&running)) {
		err = onrp_mac_zephyr_config_set(&z, &cfg);
	}
	return err;
}

uint32_t node_mac_long_id(void)
{
	return long_id;
}

int node_mac_long_id_set(uint32_t id)
{
	if (atomic_get(&running)) {
		return -EBUSY;
	}
	long_id = id != 0U ? id : identity_temp_long_id();
	node_data_init(long_id); /* the CVG's own address */
	return 0;
}

uint32_t node_mac_network_id(void)
{
	return onrp_phy_network_id(mac_phy);
}

int node_mac_network_id_set(uint32_t id)
{
	if (atomic_get(&running)) {
		return -EBUSY;
	}
	return onrp_phy_network_id_set(mac_phy, id);
}

struct onrp_mac_zephyr *node_mac_zephyr(void)
{
	return &z;
}

int node_mac_child_get(unsigned int i, struct onrp_mac_child_info *c)
{
	struct onrp_mac *m = onrp_mac_zephyr_lock(&z);
	int err = onrp_mac_child_get(m, i, c);

	onrp_mac_zephyr_unlock(&z);
	return err;
}

struct onrp_mac *node_mac_lock(void)
{
	if (!atomic_get(&running)) {
		return NULL;
	}
	return onrp_mac_zephyr_lock(&z);
}

void node_mac_unlock(void)
{
	onrp_mac_zephyr_unlock(&z);
}

int node_mac_assoc_set(bool on)
{
	assoc_on = on;
	if (!atomic_get(&running)) {
		return 0;
	}

	struct onrp_mac *m = onrp_mac_zephyr_lock(&z);
	int err = onrp_mac_pt_assoc_set(m, on);

	onrp_mac_zephyr_unlock(&z);
	return err;
}
