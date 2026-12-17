// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_owner.c
 * @brief What a gateway that runs its own network takes of its cloud's
 *        NetworkConfig (doc/architecture.org J3, role OWNER): the
 *        settings — the channel, the MAC configuration (rule C2; its
 *        version the owner counts, net_config_settings.c), the nodes'
 *        report interval — the requests (rekey_requests, K2) and its
 *        followers (followers, followers_away: a key change waits while
 *        one is away). The
 *        network's fields are not the cloud's to change: ignored if
 *        present. A follower that gets one runs its network as its own
 *        from then on.
 */

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

#include "net_config.h"
#include "net_config_priv.h"
#include "net_config_take.h"

static const char *TAG = "net_config";

/* Under the lock: what the stored parts are read into (the MAC
 * configuration on the heap, only while it is compared). */
static net_config_join_t s_join;
static net_config_keys_t s_keys;

void net_config_take_owner(const onrp_cloud_NetworkConfig *nc, net_config_mac_t *mac)
{
	net_config_mac_t *stored = malloc(sizeof(*stored));
	struct onrp_mac_cfg start;
	net_config_net_t net;
	bool was_follower;
	int counted;

	if (stored == NULL) {
		return;
	}
	net_config_lock();
	if (!net_config_net_get(&net) &&
	    (net_config_make("none stored") != ESP_OK || !net_config_net_get(&net))) {
		net_config_unlock();
		free(stored);
		return;
	}
	was_follower = net_config_role() == NET_CONFIG_FOLLOWER;
	(void)net_config_mac_get(stored);
	(void)net_config_join_get(&s_join);
	net_config_keys_get(&s_keys);
	counted = net_config_settings_count(stored, mac);
	if (counted < 0) {
		ESP_LOGW(TAG, "the cloud's MAC configuration does not decode or fit: kept v%u",
			 (unsigned)stored->version);
		*mac = *stored;
	}
	free(stored);
	net_config_cfg_initial(&start);
	if (!nc->has_channel) {
		net.channel = start.radio.channel; /* the operator set none: the settings file's */
	} else if (nc->channel <= 0xFFFFu) {
		net.channel = (uint16_t)nc->channel;
	}
	s_join.report_interval_s = nc->report_interval_s;
	if (was_follower && net_config_role_set(NET_CONFIG_OWNER) == ESP_OK) {
		ESP_LOGI(TAG, "runs the network 0x%08x as its own from now on",
			 (unsigned)net.network_id);
	}
	ESP_LOGI(TAG, "NetworkConfig v%u (owner): channel %u, reports every %u s, settings v%u%s",
		 (unsigned)nc->version, (unsigned)net.channel,
		 (unsigned)s_join.report_interval_s, (unsigned)mac->version,
		 counted > 0 ? " (new)" : "");
	(void)net_config_set(&net, mac, &s_join, &s_keys);
	if (was_follower) {
		net_config_rekey_from_keys("taken over");
	}
	net_config_rekey_followers(nc->followers, nc->followers_away);
	net_config_rekey_requests(nc->rekey_requests);
	memset(&net, 0, sizeof(net));
	memset(&s_join, 0, sizeof(s_join));
	memset(&s_keys, 0, sizeof(s_keys));
	net_config_unlock();
}
