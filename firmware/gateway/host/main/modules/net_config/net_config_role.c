// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_role.c
 * @brief What the gateway takes of its cloud's NetworkConfig
 *        (doc/architecture.org J3), in NVS (radio/role), and what goes
 *        when that cloud is forgotten (CLOUD_EVENT_FORGOTTEN):
 *   - an owner keeps its network: it lives in its gateway, a cloud only
 *     shows it — the network, the registry, the join records and the log
 *     stay, no node notices; the count of that cloud's key change
 *     requests goes with it;
 *   - a follower ran its cloud's network, which the owner runs: it goes
 *     (net_config_leave(): the radio stops it, the join server drops its
 *     nodes — NETCFG_EVENT_LEFT —, and the gateway makes a network of its
 *     own, as at a first start).
 * A board whose cloud put a new board in its place with its network (rule
 * G1, cloud/hello.c) lets it go the same way, whatever its role.
 * mqtt.c dropped its client on the same event before (app.c: it follows
 * first), so no NetworkConfig arrives in between.
 */

#include <stdatomic.h>

#include "esp_log.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "config/config.h"
#include "net_config.h"
#include "net_config_priv.h"

static const char *TAG = "net_config";

static atomic_int s_role = NET_CONFIG_OWNER; /* NVS's, read at init */

net_config_role_t net_config_role(void)
{
	return (net_config_role_t)atomic_load(&s_role);
}

esp_err_t net_config_role_set(net_config_role_t role)
{
	esp_err_t err = ESP_OK;

	if (net_config_role() != role) {
		err = config_set_u32(CFG_NET_ROLE, (uint32_t)role);
		if (err == ESP_OK) {
			atomic_store(&s_role, role);
		}
	}
	return err;
}

esp_err_t net_config_leave(const char *why)
{
	net_config_lock();
	net_config_rekey_clear();
	net_config_erase();
	ESP_LOGW(TAG, "its network is erased (%s)", why);
	tyBusPublish(NETCFG_EVENT_LEFT, NULL, 0);
	esp_err_t err = net_config_make(why);

	net_config_unlock();
	return err;
}

static void on_forgotten(const TyBusEvent *e)
{
	(void)e;
	net_config_rekey_cloud_gone();
	if (net_config_role() == NET_CONFIG_OWNER) {
		ESP_LOGI(TAG, "the cloud is forgotten: the gateway keeps its network and its nodes");
		return;
	}
	ESP_LOGW(TAG, "the cloud is forgotten: the network this gateway followed goes");
	(void)net_config_leave("it left the network it followed");
}

static const TyBusStateTableRow kTable[] = {
	{NULL, CLOUD_EVENT_FORGOTTEN, NULL, on_forgotten, NULL, NULL, false},
};

static TyBusSubscriber s_sub =
	TB_SUBSCRIBER("net_config_role", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

void net_config_role_init(void)
{
	uint32_t r = NET_CONFIG_OWNER;

	(void)config_get_u32(CFG_NET_ROLE, &r);
	atomic_store(&s_role, r == NET_CONFIG_FOLLOWER ? NET_CONFIG_FOLLOWER : NET_CONFIG_OWNER);
	tyBusSubscribe(&s_sub);
}
