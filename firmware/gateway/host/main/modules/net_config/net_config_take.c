// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_take.c
 * @brief A network from the cloud's NetworkConfig (net_config_take.h):
 *        another gateway's, followed (FOLLOWER), or a dead gateway's,
 *        taken over (RESTORE). A message that fails keeps the stored
 *        network. Keys never logged.
 */

#include <string.h>

#include "esp_log.h"

#include "modules/join_server/join_registry.h"
#include "net_config.h"
#include "net_config_priv.h"
#include "net_config_take.h"
#include "net_id.h"

static const char *TAG = "net_config";

#define LONG_RD_ID_MAX 0xFFFFFFFDu
#define NODE_ID_LAST   0xEFFFu /* the join server's IDs (doc/node/identity.org) */

/* Under the lock: the parts on their way to NVS (the keys among them). */
static net_config_join_t s_join;
static net_config_keys_t s_keys;

static bool zero(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (p[i] != 0) {
			return false;
		}
	}
	return true;
}

bool net_config_take_network(const onrp_cloud_NetworkConfig *nc, net_config_net_t *net,
			     net_config_join_t *join, net_config_keys_t *keys)
{
	struct onrp_mac_cfg start;
	/* The block: both 0 (none), or first..last within the nodes' IDs. */
	bool block_ok = (nc->long_rd_first == 0 && nc->long_rd_last == 0) ||
			(nc->long_rd_first >= 1 && nc->long_rd_first <= nc->long_rd_last &&
			 nc->long_rd_last <= NODE_ID_LAST);
	bool key_ok = nc->join_key.size == 0 || nc->join_key.size == NET_CONFIG_JOIN_KEY_LEN;
	/* The rekey part (K2): Key Indexes 0..3, a second pair complete. */
	bool other_ok = !nc->has_other_key ||
			(nc->other_key.index <= 3u && nc->other_key.index != nc->key_index &&
			 !zero(nc->other_key.integrity_key, NET_CONFIG_KEY_LEN) &&
			 !zero(nc->other_key.cipher_key, NET_CONFIG_KEY_LEN));

	key_ok = key_ok && nc->key_index <= 3u && other_ok;
	if (!net_id_ok(nc->network_id) || nc->sink_long_rd_id == 0 ||
	    nc->sink_long_rd_id > LONG_RD_ID_MAX || nc->channel > 0xFFFFu ||
	    zero(nc->mac_integrity_key, NET_CONFIG_KEY_LEN) ||
	    zero(nc->mac_cipher_key, NET_CONFIG_KEY_LEN) || !block_ok || !key_ok) {
		ESP_LOGW(TAG, "NetworkConfig v%u refused: Network ID 0x%08x, sink 0x%08x, "
			      "channel %u, keys %s — kept the stored one",
			 (unsigned)nc->version, (unsigned)nc->network_id,
			 (unsigned)nc->sink_long_rd_id, (unsigned)nc->channel,
			 zero(nc->mac_integrity_key, NET_CONFIG_KEY_LEN) ? "missing" : "set");
		return false;
	}
	net_config_cfg_initial(&start);
	*net = (net_config_net_t){
		.network_id = nc->network_id,
		.sink_long_rd_id = nc->sink_long_rd_id,
		/* None from the cloud — the host's starting value. */
		.channel = (uint16_t)(nc->has_channel ? nc->channel : start.radio.channel),
	};
	memcpy(net->key_cipher, nc->mac_cipher_key, NET_CONFIG_KEY_LEN);
	memcpy(net->key_integrity, nc->mac_integrity_key, NET_CONFIG_KEY_LEN);
	*join = (net_config_join_t){
		.has_key = nc->join_key.size == NET_CONFIG_JOIN_KEY_LEN,
		.long_first = nc->long_rd_first,
		.long_last = nc->long_rd_last,
		.report_interval_s = nc->report_interval_s,
	};
	if (join->has_key) {
		memcpy(join->key, nc->join_key.bytes, NET_CONFIG_JOIN_KEY_LEN);
	}
	*keys = (net_config_keys_t){
		.seal_index = (uint8_t)nc->key_index,
		.other_index = nc->has_other_key ? (uint8_t)nc->other_key.index : NET_CONFIG_KEY_NONE,
	};
	if (nc->has_other_key) {
		memcpy(keys->other_cipher, nc->other_key.cipher_key, NET_CONFIG_KEY_LEN);
		memcpy(keys->other_integrity, nc->other_key.integrity_key, NET_CONFIG_KEY_LEN);
	}
	return true;
}

static void wipe(net_config_net_t *net)
{
	memset(net, 0, sizeof(*net));
	memset(&s_join, 0, sizeof(s_join));
	memset(&s_keys, 0, sizeof(s_keys));
}

void net_config_take_follower(const onrp_cloud_NetworkConfig *nc, net_config_mac_t *mac)
{
	net_config_net_t net, was;
	unsigned int nodes = join_registry_count();

	net_config_lock();
	bool other = net_config_net_get(&was) && was.network_id != nc->network_id;

	if (other && nodes > 0u) {
		/* J3: only a gateway without nodes follows another network, whether
		 * it runs its own or follows one already. Its nodes hold the keys of
		 * the network it runs, and the registry, which stays, would admit
		 * them to the other one without a window. */
		ESP_LOGW(TAG, "NetworkConfig: to follow the network 0x%08x — refused, this gateway "
			      "%s (0x%08x) with %u node(s)", (unsigned)nc->network_id,
			 net_config_role() == NET_CONFIG_OWNER ? "runs its own" : "follows another",
			 (unsigned)was.network_id, nodes);
	} else if (net_config_take_network(nc, &net, &s_join, &s_keys)) {
		mac->version = net_config_mac_version(mac);
		if (net_config_role() != NET_CONFIG_FOLLOWER &&
		    net_config_role_set(NET_CONFIG_FOLLOWER) == ESP_OK) {
			ESP_LOGI(TAG, "follows the network 0x%08x from now on: another gateway runs it",
				 (unsigned)net.network_id);
		}
		/* Never log the keys. */
		ESP_LOGI(TAG, "NetworkConfig v%u (follower): Network ID 0x%08x, sink 0x%08x, "
			      "channel %u, MAC configuration v%u, %u octets, join key %s, Long RD IDs "
			      "0x%04x-0x%04x, reports every %u s, MAC keys under Key Index %u%s",
			 (unsigned)nc->version, (unsigned)net.network_id,
			 (unsigned)net.sink_long_rd_id, (unsigned)net.channel,
			 (unsigned)mac->version, (unsigned)mac->len,
			 s_join.has_key ? "set" : "none", (unsigned)s_join.long_first,
			 (unsigned)s_join.long_last, (unsigned)s_join.report_interval_s,
			 (unsigned)s_keys.seal_index,
			 s_keys.other_index == NET_CONFIG_KEY_NONE ? ""
			 : s_keys.other_index == ((s_keys.seal_index + 1u) & 3u)
				 ? ", the next handed out"
				 : ", the previous still opened");
		(void)net_config_set(&net, mac, &s_join, &s_keys);
	}
	memset(&was, 0, sizeof(was));
	wipe(&net);
	net_config_unlock();
}

void net_config_take_restore(const onrp_cloud_NetworkConfig *nc, net_config_mac_t *mac)
{
	net_config_adopt_t a = {.has_keys = true};
	net_config_net_t net, was;
	esp_err_t err;

	net_config_lock();
	if (net_config_net_get(&was) && was.network_id == nc->network_id) {
		/* Taken before: the cloud says RESTORE until its NetworkState
		 * shows this network. */
		memset(&was, 0, sizeof(was));
		net_config_take_owner(nc, mac);
		net_config_unlock();
		return;
	}
	memset(&was, 0, sizeof(was));
	if (net_config_take_network(nc, &net, &s_join, &s_keys)) {
		a.network_id = net.network_id;
		a.sink_long_rd_id = net.sink_long_rd_id;
		a.long_first = s_join.long_first;
		a.long_last = s_join.long_last;
		memcpy(a.join_key, s_join.key, sizeof(a.join_key));
		memcpy(a.key_cipher, net.key_cipher, sizeof(a.key_cipher));
		memcpy(a.key_integrity, net.key_integrity, sizeof(a.key_integrity));
		a.keys = s_keys;
		mac->version = net_config_mac_version(mac); /* the dead gateway's count goes on */
		a.settings = mac;
		err = s_join.has_key ? net_config_adopt(&a, "taken over from the cloud")
				     : ESP_ERR_INVALID_ARG;
		if (err == ESP_OK) {
			net_config_take_owner(nc, mac); /* the rest, as an owner's: the same settings */
		} else {
			ESP_LOGW(TAG, "NetworkConfig: to take over the network 0x%08x — refused: %s",
				 (unsigned)nc->network_id,
				 err == ESP_ERR_INVALID_STATE ? "this gateway has nodes"
				 : err == ESP_ERR_INVALID_ARG ? "no join key in it"
							      : esp_err_to_name(err));
		}
	}
	memset(&a, 0, sizeof(a));
	wipe(&net);
	net_config_unlock();
}
