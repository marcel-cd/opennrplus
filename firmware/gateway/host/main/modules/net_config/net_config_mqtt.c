// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_mqtt.c
 * @brief The cloud's NetworkConfig (retained, tb/<gw>/network) into
 *        net_config (proto/cloud-downlink_001.proto), by its role
 *        (doc/architecture.org J3; net_config_take.h): OWNER the settings
 *        and the requests, FOLLOWER another gateway's network, RESTORE a
 *        dead gateway's network as its own.
 *
 * The MAC configuration (an onrp.cfg.MacConfig, what the cloud changed)
 * is kept as it came; net_config_cfg.c puts it onto the host's starting
 * values and checks the result — for the radio (`!C`) and the join
 * server alike (rule C2). One larger than a valid one fails the message.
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
#include "net_config_take.h"

static const char *TAG = "net_config";

#define NETWORK_TOPIC     "network"  /* below tb/<gw>/ */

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

/* What a NetworkConfig is decoded into: too large for the esp-mqtt
 * task's stack. One message at a time; zeroed after each (they hold the
 * network's keys). */
static onrp_cloud_DownlinkEnvelope env;
static net_config_mac_t mac;

static void take(const void *data, size_t data_len)
{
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

	switch (nc->role) {
	case onrp_cloud_NetworkConfig_Role_OWNER:
		net_config_take_owner(nc, &mac);
		break;
	case onrp_cloud_NetworkConfig_Role_FOLLOWER:
		net_config_take_follower(nc, &mac);
		break;
	case onrp_cloud_NetworkConfig_Role_RESTORE:
		net_config_take_restore(nc, &mac);
		break;
	default:
		ESP_LOGW(TAG, "NetworkConfig v%u with role %d: not known to this firmware — ignored",
			 (unsigned)nc->version, (int)nc->role);
		break;
	}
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
