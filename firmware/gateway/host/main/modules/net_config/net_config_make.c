// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_make.c
 * @brief A network of the gateway's own (doc/architecture.org J3): made
 *        new at its first start, or taken over from a dead gateway (its
 *        backup, the cloud's NetworkConfig RESTORE). Either way the
 *        gateway is its owner from then on (net_config_role.c) and runs
 *        its key changes (net_config_rekey.c).
 *
 * A new one: a random Network ID with neither its 24 MSB nor its 8 LSB
 * zero (TS 103 636-4 4.2.3.1, net_id.c); random MAC keys under Key Index
 * 0, no second pair (K2); the sink's Long RD ID 0x0001 and the nodes'
 * 0x0100..0x01FF — the shape of a cloud's block 1 (TS 103 636-4 4.2.3.2;
 * the registry holds 128 of them); the gateway's own join key (join/sk,
 * K1); the settings file's channel and MAC configuration, version 0
 * (C2). Keys never logged.
 */

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"

#include "modules/join_server/join_registry.h"
#include "modules/join_server/join_server.h"
#include "net_config.h"
#include "net_config_priv.h"
#include "net_id.h"

static const char *TAG = "net_config";

#define SINK_LONG_RD_ID  0x0001u
#define NODES_FIRST      0x0100u
#define NODES_LAST       0x01FFu
#define LONG_RD_ID_MAX   0xFFFFFFFDu /* 4.2.3.2: above it reserved */
#define NODE_ID_LAST     0xEFFFu     /* the join server's IDs (doc/node/identity.org) */

/* Under the lock: the parts on their way to NVS (the keys among them);
 * the MAC configuration on the heap, only while it is stored. */
static net_config_join_t s_join;
static net_config_keys_t s_keys;

static void wipe(net_config_net_t *net)
{
	memset(net, 0, sizeof(*net));
	memset(&s_join, 0, sizeof(s_join));
	memset(&s_keys, 0, sizeof(s_keys));
}

esp_err_t net_config_make(const char *why)
{
	struct onrp_mac_cfg start;
	net_config_net_t net = {.sink_long_rd_id = SINK_LONG_RD_ID};
	net_config_mac_t *mac = calloc(1, sizeof(*mac)); /* the settings file's, version 0 */
	esp_err_t err;

	if (mac == NULL) {
		return ESP_ERR_NO_MEM;
	}
	net_config_cfg_initial(&start);
	net_config_lock();
	s_join = (net_config_join_t){.has_key = true, .long_first = NODES_FIRST,
				     .long_last = NODES_LAST};
	s_keys = (net_config_keys_t){.seal_index = 0, .other_index = NET_CONFIG_KEY_NONE};
	err = join_server_own_key(s_join.key);
	net.network_id = net_id_draw(esp_random);
	net.channel = start.radio.channel;
	esp_fill_random(net.key_cipher, sizeof(net.key_cipher));
	esp_fill_random(net.key_integrity, sizeof(net.key_integrity));
	err = err == ESP_OK ? net_config_role_set(NET_CONFIG_OWNER) : err;
	err = err == ESP_OK ? net_config_set(&net, mac, &s_join, &s_keys) : err;
	free(mac);
	if (err == ESP_OK) {
		net_config_rekey_from_keys(why); /* none */
		ESP_LOGI(TAG, "made its network 0x%08x (%s): sink 0x%04x, nodes 0x%04x-0x%04x, "
			      "channel %u", (unsigned)net.network_id, why,
			 (unsigned)SINK_LONG_RD_ID, (unsigned)NODES_FIRST, (unsigned)NODES_LAST,
			 (unsigned)net.channel);
	} else {
		ESP_LOGE(TAG, "no network made (%s): %s", why, esp_err_to_name(err));
	}
	wipe(&net);
	net_config_unlock();
	return err;
}

static bool adopt_ok(const net_config_adopt_t *a)
{
	bool block_ok = (a->long_first == 0u && a->long_last == 0u) ||
			(a->long_first >= 1u && a->long_first <= a->long_last &&
			 a->long_last <= NODE_ID_LAST);

	return net_id_ok(a->network_id) && a->sink_long_rd_id != 0u &&
	       a->sink_long_rd_id <= LONG_RD_ID_MAX && block_ok &&
	       (!a->has_keys || (a->keys.seal_index <= 3u &&
				 (a->keys.other_index <= 3u ||
				  a->keys.other_index == NET_CONFIG_KEY_NONE)));
}

esp_err_t net_config_adopt(const net_config_adopt_t *a, const char *why)
{
	struct onrp_mac_cfg start;
	net_config_net_t net;
	net_config_mac_t *mac;
	uint32_t report_s;
	esp_err_t err;

	if (!adopt_ok(a)) {
		return ESP_ERR_INVALID_ARG;
	}
	mac = calloc(1, sizeof(*mac));
	if (mac == NULL) {
		return ESP_ERR_NO_MEM;
	}
	net_config_lock();
	if (join_registry_count() > 0u) {
		net_config_unlock();
		free(mac);
		return ESP_ERR_INVALID_STATE; /* its nodes would lose their network */
	}
	/* What the gateway has: its channel, MAC configuration, report interval. */
	if (!net_config_net_get(&net)) {
		net_config_cfg_initial(&start);
		net.channel = start.radio.channel;
	}
	if (a->settings != NULL) {
		*mac = *a->settings;
	} else {
		(void)net_config_mac_get(mac);
	}
	report_s = net_config_join_get(&s_join) ? s_join.report_interval_s : 0u;
	s_join = (net_config_join_t){.has_key = true, .long_first = a->long_first,
				     .long_last = a->long_last, .report_interval_s = report_s};
	memcpy(s_join.key, a->join_key, sizeof(s_join.key));
	net.network_id = a->network_id;
	net.sink_long_rd_id = a->sink_long_rd_id;
	if (a->has_keys) {
		memcpy(net.key_cipher, a->key_cipher, sizeof(net.key_cipher));
		memcpy(net.key_integrity, a->key_integrity, sizeof(net.key_integrity));
		s_keys = a->keys;
	} else {
		esp_fill_random(net.key_cipher, sizeof(net.key_cipher));
		esp_fill_random(net.key_integrity, sizeof(net.key_integrity));
		s_keys = (net_config_keys_t){.seal_index = 0, .other_index = NET_CONFIG_KEY_NONE};
	}
	err = net_config_role_set(NET_CONFIG_OWNER);
	err = err == ESP_OK ? net_config_set(&net, mac, &s_join, &s_keys) : err;
	free(mac);
	if (err == ESP_OK) {
		net_config_rekey_cloud_gone(); /* the next count of a cloud is where it stands */
		net_config_rekey_from_keys(why);
		ESP_LOGI(TAG, "took the network 0x%08x as its own (%s): sink 0x%08x, nodes "
			      "0x%04x-0x%04x, Key Index %u", (unsigned)net.network_id, why,
			 (unsigned)net.sink_long_rd_id, (unsigned)s_join.long_first,
			 (unsigned)s_join.long_last, (unsigned)s_keys.seal_index);
	}
	wipe(&net);
	net_config_unlock();
	return err;
}
