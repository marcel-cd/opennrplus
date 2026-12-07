// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file gw_settings.c
 * @brief What the gateway was built with, to the cloud (plan 4.10b,
 *        doc/stack/settings.org), which keeps no copy of the keys: the
 *        radio's `!S` parts — encoded onrp.settings.Settings, unread —
 *        concatenated (protobuf merges them: each singular field is in
 *        one part, the repeated ones add up), then the host's own part
 *        (its settings file's name, the MAC settings' starting values —
 *        the host's, rule C2: gw_settings_mac.c — and the apps' settings
 *        it hands out as onrp.settings.AppConfig: the file's, the
 *        running, the safe range; plan 4.5d-3a), published retained as
 *        UplinkEnvelope.gateway_settings on tb/<gw>/gw/settings. Again
 *        whenever the radio sends them again (after `!V` — asked for at
 *        every broker connect — and after a configuration applied). In
 *        the slip_rx task; the buffers on the heap, only while a report
 *        is put together.
 */

#include "gw_settings.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "sdkconfig.h"

#include "cloud-uplink_001.pb.h"
#include "pb_encode.h"
#include "settings_001.pb.h"

#include <onrp/join/cojp.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "modules/mqtt/mqtt.h"
#include "gw_settings_priv.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "gw_settings";

#define TOPIC     "gw/settings" /* below tb/<gw>/ */
#define PARTS_MAX 4096U         /* the radio's parts together */
/* The host's part: a whole MacConfig (ONRP_MAC_CFG_PB_MAX holds the
 * largest valid one) and the rest (names, the apps' settings). */
#define HOST_MAX  (ONRP_MAC_CFG_PB_MAX + 192U)
#define ENV_MAX   64U           /* the envelope around them */

/* The report interval the join server hands out (C1): 10 s .. a day. */
#define REPORT_INTERVAL_MIN 10
#define REPORT_INTERVAL_MAX 86400

/* A diagnostics round every (plan 6.3b): the cloud's command carries it;
 * the file's value, the cloud may set another, 10 s .. an hour. */
#define DIAG_INTERVAL_MIN 10
#define DIAG_INTERVAL_MAX 3600

static uint8_t *parts; /* the slip_rx task's */
static size_t used;
static unsigned next;

/* The apps' settings (Kconfig.apps): the file's values, the running ones
 * and their ranges, by field (rule C2). */
static void app_part(onrp_settings_Settings *m)
{
	net_config_join_t j;
	uint32_t report = CONFIG_ONRP_APP_REPORT_INTERVAL_S;

	if (net_config_join_get(&j) && j.report_interval_s != 0U) {
		report = j.report_interval_s;
	}
	memset(&j, 0, sizeof(j)); /* it held the network's join key */
	m->has_app_initial = m->has_app_value = m->has_app_min = m->has_app_max = true;
	m->app_initial = (onrp_settings_AppConfig){
		.has_report_interval_s = true, .report_interval_s = CONFIG_ONRP_APP_REPORT_INTERVAL_S,
		.has_diag_interval_s = true, .diag_interval_s = CONFIG_ONRP_APP_DIAG_INTERVAL_S};
	m->app_value = m->app_initial;
	m->app_value.report_interval_s = report;
	m->app_min = (onrp_settings_AppConfig){
		.has_report_interval_s = true, .report_interval_s = REPORT_INTERVAL_MIN,
		.has_diag_interval_s = true, .diag_interval_s = DIAG_INTERVAL_MIN};
	m->app_max = (onrp_settings_AppConfig){
		.has_report_interval_s = true, .report_interval_s = REPORT_INTERVAL_MAX,
		.has_diag_interval_s = true, .diag_interval_s = DIAG_INTERVAL_MAX};
}

static bool enc_mac(pb_ostream_t *s, const pb_field_t *f, void *const *arg)
{
	return pb_encode_tag_for_field(s, f) &&
	       pb_encode_submessage(s, onrp_cfg_MacConfig_fields, *arg);
}

/* The radio's parts, the host's part after them, the envelope around. */
static void publish(void)
{
	static onrp_settings_Settings host;
	static onrp_cloud_UplinkEnvelope env;
	pb_ostream_t s = pb_ostream_from_buffer(parts + used, HOST_MAX);
	size_t cap = used + HOST_MAX + ENV_MAX;
	uint8_t *out = malloc(cap);
	onrp_cfg_MacConfig *initial = gw_settings_mac_initial();
	const char *why = out == NULL || initial == NULL ? "no memory" : NULL;
	time_t now = 0;
	bool ok;

	memset(&host, 0, sizeof(host));
	strncpy(host.host_conf_name, CONFIG_ONRP_CONF_NAME, sizeof(host.host_conf_name) - 1);
	if (initial != NULL) {
		/* The MAC settings' starting values: the host's (C2). */
		host.mac_initial.funcs.encode = enc_mac;
		host.mac_initial.arg = initial;
	}
	app_part(&host);
	host.node_mac_config_max = ONRP_COJP_MAC_CFG_MAX; /* join_update.c (4.5d-3c) */
	ok = why == NULL && pb_encode(&s, onrp_settings_Settings_fields, &host);
	free(initial);
	if (!ok) {
		ESP_LOGW(TAG, "host part: %s", why != NULL ? why : PB_GET_ERROR(&s));
		free(out);
		return;
	}
	used += s.bytes_written;

	memset(&env, 0, sizeof(env));
	time(&now);
	env.has_ts = true;
	env.ts.seconds = (int64_t)now;
	(void)identity_get_code(env.gateway_code, sizeof(env.gateway_code));

	pb_ostream_t o = pb_ostream_from_buffer(out, cap);

	ok = pb_encode(&o, onrp_cloud_UplinkEnvelope_fields, &env) &&
	     pb_encode_tag(&o, PB_WT_STRING, onrp_cloud_UplinkEnvelope_gateway_settings_tag) &&
	     pb_encode_varint(&o, used) && pb_write(&o, parts, used);

	if (!ok || mqtt_publish_tb_proto_retained(TOPIC, out, o.bytes_written) < 0) {
		ESP_LOGW(TAG, "settings not published (%s)", ok ? "MQTT" : PB_GET_ERROR(&o));
	} else {
		ESP_LOGI(TAG, "settings of %s to the cloud: %u octets", CONFIG_ONRP_CONF_NAME,
		         (unsigned)o.bytes_written);
	}
	free(out);
}

static void on_part(uint8_t index, uint8_t total, const uint8_t *part, size_t len)
{
	if (index == 0) {
		used = 0;
		next = 0;
		if (parts == NULL) {
			parts = malloc(PARTS_MAX + HOST_MAX);
		}
	}
	if (parts == NULL || index != next || used + len > PARTS_MAX) {
		if (next != UINT_MAX) {
			ESP_LOGW(TAG, "part %u of %u: %s — dropped until the next report", index,
			         total, parts == NULL ? "no memory" : "out of order or too long");
		}
		next = UINT_MAX;
		return;
	}
	memcpy(parts + used, part, len);
	used += len;
	if (++next == total) {
		publish();
		free(parts);
		parts = NULL;
		next = UINT_MAX;
	}
}

/* At every broker connect the radio sends them again (`?V`: `!V`, `!A`,
 * `!S`): one that came before the connection is not lost, and the
 * retained report follows a reconnect. */
static void act_on_broker_connected(const TyBusEvent *e)
{
	static const uint8_t q[] = {'?', 'V'};

	(void)e;
	(void)slip_bridge_send(q, sizeof(q));
}

static const TyBusStateTableRow kTable[] = {
	{NULL, BROKER_EVENT_CONNECTED, NULL, act_on_broker_connected, NULL, NULL, false},
};

static TyBusSubscriber s_sub =
	TB_SUBSCRIBER("gw_settings", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t gw_settings_init(void)
{
	next = UINT_MAX;
	slip_bridge_on_settings(on_part);
	tyBusSubscribe(&s_sub);
	return ESP_OK;
}
