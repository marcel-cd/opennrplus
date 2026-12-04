// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The operator's joining command (plan 3.4d2, doc/architecture.org J2
 * Remote): JoinCommand on tb/<gw>/join/cmd (proto/cloud-downlink_001),
 * not retained — joining opened for a time, until closed, or closed.
 * Subscribed once the gateway is enrolled.
 */

#include <string.h>

#include "esp_log.h"

#include "cloud-downlink_001.pb.h"
#include "pb_decode.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "join_priv.h"
#include "join_server.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "join_cmd";

#define CMD_TOPIC "join/cmd" /* below tb/<gw>/ */

static bool s_subscribed;

static void on_cmd(const char *topic, size_t topic_len, const void *data, size_t data_len,
		   void *user)
{
	/* esp-mqtt task, one message at a time; the envelope's union is
	 * large: not on its stack */
	static onrp_cloud_DownlinkEnvelope env;
	pb_istream_t stream = pb_istream_from_buffer(data, data_len);

	(void)topic;
	(void)topic_len;
	(void)user;
	memset(&env, 0, sizeof(env));
	if (!pb_decode(&stream, onrp_cloud_DownlinkEnvelope_fields, &env) ||
	    env.which_payload != onrp_cloud_DownlinkEnvelope_join_command_tag) {
		ESP_LOGW(TAG, "not a JoinCommand: ignored");
		return;
	}
	uint32_t open_s = env.payload.join_command.open_s;

	ESP_LOGI(TAG, "the operator: joining %s", open_s == 0U ? "closed" : "open (Remote)");
	join_server_remote(open_s);
}

static void subscribe(void)
{
	/* QoS 1; mqtt prefixes tb/<serial>/ on every connect */
	if (!s_subscribed && mqtt_subscribe_tb(CMD_TOPIC, 1, on_cmd, NULL) == ESP_OK) {
		s_subscribed = true;
	}
}

static void on_enrolled(const TyBusEvent *e)
{
	(void)e;
	subscribe();
}

static const TyBusStateTableRow kTable[] = {
	{NULL, CLOUD_EVENT_ENROLLED, NULL, on_enrolled, NULL, NULL, false},
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("join_cmd", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

void join_cmd_init(void)
{
	tyBusSubscribe(&s_sub);
	if (identity_is_enrolled()) {
		subscribe(); /* enrolled before this boot: no ENROLLED event */
	}
}
