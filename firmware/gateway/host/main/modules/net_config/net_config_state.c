// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_state.c
 * @brief The network this gateway runs, to its cloud
 *        (doc/architecture.org J3; proto/cloud-uplink_001.proto
 *        NetworkState): what the cloud shows of it and keeps as its
 *        backup — with it a board that replaces this one takes the
 *        network over (NetworkConfig RESTORE). Retained on
 *        tb/<gw>/network/state as UplinkEnvelope.network_state, at each
 *        broker connect and at every change (keys and a key change's
 *        phase, the settings' version, the nodes). An owner's only: a
 *        follower's network is the owner's to report.
 *
 * It carries the network's keys and its join key: only in the gateway's
 * mTLS session, never logged; the buffers are wiped after each. Changes
 * are coalesced: one publish pending at a time, on the bus task.
 */

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"

#include "cloud-uplink_001.pb.h"
#include "pb_encode.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "modules/join_server/join_registry.h"
#include "modules/join_server/join_server.h"
#include "modules/mqtt/mqtt.h"
#include "net_config.h"
#include "net_config_priv.h"

static const char *TAG = "net_config";

#define TOPIC   "network/state" /* below tb/<gw>/ */
#define OUT_MAX 384U            /* the envelope with a NetworkState: ~240 octets */

TB_EVENT_NAME(NETCFG, STATE);

static atomic_bool s_pending;

void net_config_state_changed(void)
{
	if (!atomic_exchange(&s_pending, true)) {
		tyBusPublish(NETCFG_EVENT_STATE, NULL, 0);
	}
}

/* The network into st; false: none stored. */
static bool fill(onrp_cloud_NetworkState *st)
{
	net_config_net_t n;
	net_config_keys_t k;
	net_config_join_t j;
	net_config_rekey_t r;
	uint32_t settings_v;

	if (!net_config_net_get(&n)) {
		return false;
	}
	net_config_keys_get(&k);
	net_config_rekey_get(&r);
	{
		net_config_mac_t *m = malloc(sizeof(*m));

		settings_v = m != NULL && net_config_mac_get(m) ? m->version : 0u;
		free(m);
	}
	st->network_id = n.network_id;
	st->sink_long_rd_id = n.sink_long_rd_id;
	st->channel = n.channel;
	st->key_index = k.seal_index;
	memcpy(st->mac_integrity_key, n.key_integrity, sizeof(st->mac_integrity_key));
	memcpy(st->mac_cipher_key, n.key_cipher, sizeof(st->mac_cipher_key));
	st->other_index = k.other_index;
	if (k.other_index != NET_CONFIG_KEY_NONE) {
		st->other_integrity_key.size = NET_CONFIG_KEY_LEN;
		memcpy(st->other_integrity_key.bytes, k.other_integrity, NET_CONFIG_KEY_LEN);
		st->other_cipher_key.size = NET_CONFIG_KEY_LEN;
		memcpy(st->other_cipher_key.bytes, k.other_cipher, NET_CONFIG_KEY_LEN);
	}
	st->phase = (onrp_cloud_NetworkState_Phase)r.phase;
	st->phase_s = r.age_s;
	strlcpy(st->reason, r.reason, sizeof(st->reason));
	/* The join key the nodes pinned: the network's, else the gateway's own. */
	if ((net_config_join_get(&j) && j.has_key) || join_server_own_key(j.key) == ESP_OK) {
		st->join_key.size = NET_CONFIG_JOIN_KEY_LEN;
		memcpy(st->join_key.bytes, j.key, NET_CONFIG_JOIN_KEY_LEN);
	}
	st->long_rd_first = j.long_first;
	st->long_rd_last = j.long_last;
	st->settings_version = settings_v;
	st->rekey_requests = r.requests;
	st->nodes = join_registry_count();
	memset(&n, 0, sizeof(n));
	memset(&k, 0, sizeof(k));
	memset(&j, 0, sizeof(j));
	return true;
}

static void publish(const TyBusEvent *e)
{
	onrp_cloud_UplinkEnvelope *env;
	uint8_t *out;
	time_t now = 0;

	(void)e;
	atomic_store(&s_pending, false);
	if (!mqtt_is_connected()) {
		return; /* at the next connect */
	}
	if (net_config_role() != NET_CONFIG_OWNER) {
		/* A follower reports none: a state it left as an owner goes from
		 * the broker (an empty retained message), so the cloud never takes
		 * it for this gateway's network. */
		static const uint8_t none;

		(void)mqtt_publish_tb_proto_retained(TOPIC, &none, 0);
		return;
	}
	env = calloc(1, sizeof(*env));
	out = malloc(OUT_MAX);
	if (env == NULL || out == NULL || !fill(&env->payload.network_state)) {
		free(env);
		free(out);
		return;
	}
	time(&now);
	env->has_ts = true;
	env->ts.seconds = (int64_t)now;
	(void)identity_get_code(env->gateway_code, sizeof(env->gateway_code));
	env->which_payload = onrp_cloud_UplinkEnvelope_network_state_tag;

	pb_ostream_t o = pb_ostream_from_buffer(out, OUT_MAX);
	bool ok = pb_encode(&o, onrp_cloud_UplinkEnvelope_fields, env);

	if (!ok || mqtt_publish_tb_proto_retained(TOPIC, out, o.bytes_written) < 0) {
		ESP_LOGW(TAG, "network state not published (%s)", ok ? "MQTT" : PB_GET_ERROR(&o));
	} else {
		ESP_LOGI(TAG, "network state to the cloud: 0x%08x, Key Index %u, phase %u, %u node(s)",
			 (unsigned)env->payload.network_state.network_id,
			 (unsigned)env->payload.network_state.key_index,
			 (unsigned)env->payload.network_state.phase,
			 (unsigned)env->payload.network_state.nodes);
	}
	memset(env, 0, sizeof(*env));
	memset(out, 0, OUT_MAX);
	free(env);
	free(out);
}

static const TyBusStateTableRow kTable[] = {
	{NULL, BROKER_EVENT_CONNECTED, NULL, publish, NULL, NULL, false},
	{NULL, NETCFG_EVENT_STATE, NULL, publish, NULL, NULL, false},
};

static TyBusSubscriber s_sub =
	TB_SUBSCRIBER("net_config_state", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

void net_config_state_init(void)
{
	tyBusSubscribe(&s_sub);
}
