// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_mqtt.c
 * @brief The cloud's NetworkConfig (retained, tb/<gw>/network) into
 *        net_config (plan 2.4, proto/cloud-downlink_001.proto).
 *
 * Checked before it is taken: a Network ID with neither its 24 MSB nor
 * its 8 LSB zero (TS 103 636-4 4.2.3.1), a Long RD ID of the sink that is
 * not reserved (4.2.3.2), both keys set. A message that fails keeps the
 * stored configuration. The MAC configuration (an onrp.cfg.MacConfig,
 * plan 4.5d-3a: what the cloud changed) is kept as it came;
 * net_config_cfg.c puts it onto the host's starting values and checks
 * the result — for the radio (`!C`) and the join server alike (rule C2).
 * One larger than a valid one fails the message.
 */

#include <string.h>

#include "esp_log.h"

#include "pb_decode.h"
#include "cloud-downlink_001.pb.h"
#include "mac-config_001.pb.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "modules/mqtt/mqtt.h"
#include "net_config.h"
#include "net_config_priv.h"

static const char *TAG = "net_config";

#define NETWORK_TOPIC     "network"  /* below tb/<gw>/ */
#define LONG_RD_ID_MAX    0xFFFFFFFDu
#define NODE_ID_LAST      0xEFFFu    /* the join server's IDs (doc/node/identity.org) */

static bool s_subscribed;

/* The `mac_config` field: its octets as they came, unread. */
static bool read_mac(pb_istream_t *stream, const pb_field_t *field, void **arg)
{
	net_config_mac_t *m = *arg;
	size_t n = stream->bytes_left;

	(void)field;
	if (n > sizeof(m->pb)) {
		ESP_LOGW(TAG, "a MAC configuration of %u octets: larger than a valid one",
		         (unsigned)n);
		return false;
	}
	m->len = (uint16_t)n;
	return pb_read(stream, m->pb, n);
}

/* The MacConfig's own version (field 1; the cloud counts it up only when
 * the MAC settings change, plan 4.5d-3c), 0 if it has none. */
static uint32_t mac_version(const net_config_mac_t *m)
{
	pb_istream_t s = pb_istream_from_buffer(m->pb, m->len);
	pb_wire_type_t wt;
	uint32_t tag, v;
	bool eof;

	while (pb_decode_tag(&s, &wt, &tag, &eof)) {
		if (tag == onrp_cfg_MacConfig_version_tag && wt == PB_WT_VARINT) {
			return pb_decode_varint32(&s, &v) ? v : 0U;
		}
		if (!pb_skip_field(&s, wt)) {
			break;
		}
	}
	return 0U;
}

/* nanopb chose the network_config variant and cleared it: attach the
 * `mac_config` reader (the pattern of device_roster.c). */
static bool setup_cb(pb_istream_t *s, const pb_field_t *field, void **arg)
{
	(void)s;
	if (field->tag != onrp_cloud_DownlinkEnvelope_network_config_tag) {
		return true;
	}
	onrp_cloud_NetworkConfig *nc = field->pData;
	nc->mac_config.funcs.decode = read_mac;
	nc->mac_config.arg = *arg;
	return true;
}

static bool id_ok(uint32_t id)
{
	return (id & 0xFFu) != 0 && (id >> 8) != 0;
}

static bool zero(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (p[i] != 0) {
			return false;
		}
	}
	return true;
}

/* What a NetworkConfig is decoded into: too large for the esp-mqtt
 * task's stack. One message at a time; zeroed after each (they hold the
 * network's keys). */
static onrp_cloud_DownlinkEnvelope env;
static net_config_mac_t mac;
static net_config_join_t join;
static net_config_keys_t keys;

static void take(const void *data, size_t data_len)
{
	struct onrp_mac_cfg start;
	net_config_net_t net;

	env.cb_payload.funcs.decode = setup_cb;
	env.cb_payload.arg = &mac;

	pb_istream_t stream = pb_istream_from_buffer(data, data_len);

	if (!pb_decode(&stream, onrp_cloud_DownlinkEnvelope_fields, &env)) {
		ESP_LOGW(TAG, "NetworkConfig decode failed: %s — kept the stored one",
		         PB_GET_ERROR(&stream));
		return;
	}
	if (env.which_payload != onrp_cloud_DownlinkEnvelope_network_config_tag) {
		ESP_LOGW(TAG, "unexpected variant %u on network — ignored",
		         (unsigned)env.which_payload);
		return;
	}

	const onrp_cloud_NetworkConfig *nc = &env.payload.network_config;

	/* The block: both 0 (none), or first..last within the nodes' IDs. */
	bool block_ok = (nc->long_rd_first == 0 && nc->long_rd_last == 0) ||
	                (nc->long_rd_first >= 1 && nc->long_rd_first <= nc->long_rd_last &&
	                 nc->long_rd_last <= NODE_ID_LAST);
	bool key_ok = nc->join_key.size == 0 || nc->join_key.size == NET_CONFIG_JOIN_KEY_LEN;
	/* The rekey part (5.5): Key Indexes 0..3, a second pair complete. */
	bool other_ok = !nc->has_other_key ||
	                (nc->other_key.index <= 3u && nc->other_key.index != nc->key_index &&
	                 !zero(nc->other_key.integrity_key, NET_CONFIG_KEY_LEN) &&
	                 !zero(nc->other_key.cipher_key, NET_CONFIG_KEY_LEN));

	key_ok = key_ok && nc->key_index <= 3u && other_ok;

	if (!id_ok(nc->network_id) || nc->sink_long_rd_id == 0 ||
	    nc->sink_long_rd_id > LONG_RD_ID_MAX || nc->channel > 0xFFFFu ||
	    zero(nc->mac_integrity_key, NET_CONFIG_KEY_LEN) ||
	    zero(nc->mac_cipher_key, NET_CONFIG_KEY_LEN) || !block_ok || !key_ok) {
		ESP_LOGW(TAG, "NetworkConfig v%u refused: Network ID 0x%08x, sink 0x%08x, "
		              "channel %u, keys %s — kept the stored one",
		         (unsigned)nc->version, (unsigned)nc->network_id,
		         (unsigned)nc->sink_long_rd_id, (unsigned)nc->channel,
		         zero(nc->mac_integrity_key, NET_CONFIG_KEY_LEN) ? "missing" : "set");
		return;
	}
	net_config_cfg_initial(&start);
	net = (net_config_net_t){
		.network_id = nc->network_id,
		.sink_long_rd_id = nc->sink_long_rd_id,
		/* Plan 4.10b: none from the cloud — the host's starting value. */
		.channel = (uint16_t)(nc->has_channel ? nc->channel : start.radio.channel),
	};
	memcpy(net.key_cipher, nc->mac_cipher_key, NET_CONFIG_KEY_LEN);
	memcpy(net.key_integrity, nc->mac_integrity_key, NET_CONFIG_KEY_LEN);
	mac.version = mac_version(&mac);
	join = (net_config_join_t){
		.has_key = nc->join_key.size == NET_CONFIG_JOIN_KEY_LEN,
		.long_first = nc->long_rd_first,
		.long_last = nc->long_rd_last,
		.report_interval_s = nc->report_interval_s,
	};
	if (join.has_key) {
		memcpy(join.key, nc->join_key.bytes, NET_CONFIG_JOIN_KEY_LEN);
	}
	keys = (net_config_keys_t){
		.seal_index = (uint8_t)nc->key_index,
		.other_index = nc->has_other_key ? (uint8_t)nc->other_key.index : NET_CONFIG_KEY_NONE,
	};
	if (nc->has_other_key) {
		memcpy(keys.other_cipher, nc->other_key.cipher_key, NET_CONFIG_KEY_LEN);
		memcpy(keys.other_integrity, nc->other_key.integrity_key, NET_CONFIG_KEY_LEN);
	}
	/* Never log the keys. */
	ESP_LOGI(TAG, "NetworkConfig v%u from the cloud: Network ID 0x%08x, sink 0x%08x, "
	              "channel %u, MAC configuration %u octets, join key %s, Long RD IDs 0x%04x-0x%04x, "
	              "reports every %u s, MAC keys under Key Index %u%s",
	         (unsigned)nc->version, (unsigned)net.network_id,
	         (unsigned)net.sink_long_rd_id, (unsigned)net.channel, (unsigned)mac.len,
	         join.has_key ? "set" : "none", (unsigned)join.long_first,
	         (unsigned)join.long_last, (unsigned)join.report_interval_s,
	         (unsigned)keys.seal_index,
	         keys.other_index == NET_CONFIG_KEY_NONE ? ""
	         : keys.other_index == ((keys.seal_index + 1u) & 3u) ? ", the next handed out"
	                                                             : ", the previous still opened");
	(void)net_config_set(&net, &mac, &join, &keys);
	memset(&net, 0, sizeof(net));
}

static void on_network(const char *topic, size_t topic_len, const void *data,
                       size_t data_len, void *user)
{
	(void)topic;
	(void)topic_len;
	(void)user;
	take(data, data_len);
	/* Taken or refused: no copy of it stays in RAM. */
	memset(&env, 0, sizeof(env));
	memset(&mac, 0, sizeof(mac));
	memset(&join, 0, sizeof(join));
	memset(&keys, 0, sizeof(keys));
}

static void subscribe(void)
{
	if (s_subscribed) {
		return;
	}
	/* mqtt prefixes tb/<serial>/ on every connect. Retained: the broker
	 * replays the latest at every (re-)subscription. */
	if (mqtt_subscribe_tb(NETWORK_TOPIC, /*qos=*/1, on_network, NULL) == ESP_OK) {
		s_subscribed = true;
	}
}

static void on_enrolled(const TyBusEvent *e)
{
	(void)e;
	subscribe();
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, CLOUD_EVENT_ENROLLED, NULL, on_enrolled, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
	"net_config_mqtt", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

void net_config_mqtt_init(void)
{
	tyBusSubscribe(&s_sub);
	if (identity_is_enrolled()) {
		subscribe(); /* enrolled before this boot: no ENROLLED event */
	}
}
