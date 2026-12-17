// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_diag — see gw_diag.h. The window and the round (tybus task); the
 * sections out (gw_diag_pub.c). The command comes in the esp-mqtt task,
 * the radio's sections in slip_rx; the round's number and the window
 * are atomics. The interval is clamped to 10 s .. 1 h, the time to a
 * day (impl., as the node).
 */

#include <stdatomic.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#include "cloud-downlink_001.pb.h"
#include "pb_decode.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "gw_diag.h"
#include "gw_diag_priv.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "gw_diag";

#define CMD_TOPIC      "diag/cmd" /* below tb/<gw>/ */
#define INTERVAL_MIN_S 10U
#define INTERVAL_MAX_S 3600U
#define SECONDS_MAX    86400U

TB_EVENT_NAME(DIAG, TICK);

static esp_timer_handle_t s_timer;
static _Atomic int64_t s_until_us; /* 0: off */
static atomic_uint s_seq;
static bool s_subscribed;

static void tick_cb(void *arg)
{
	(void)arg;
	tyBusPublish(DIAG_EVENT_TICK, NULL, 0);
}

static void on_tick(const TyBusEvent *e)
{
	(void)e;
	int64_t until = atomic_load(&s_until_us);

	if (until == 0) {
		return;
	}
	if (esp_timer_get_time() >= until) {
		atomic_store(&s_until_us, 0);
		esp_timer_stop(s_timer);
		ESP_LOGI(TAG, "diagnostics ended after %u round(s)", (unsigned)atomic_load(&s_seq));
		return;
	}
	uint32_t seq = atomic_fetch_add(&s_seq, 1) + 1;

	gw_diag_pub_host(seq);
	if (slip_bridge_send_diag_query(seq) != ESP_OK) {
		ESP_LOGW(TAG, "round %u: the radio not asked", (unsigned)seq);
	}
}

/* esp-mqtt task. */
static void on_cmd(const char *topic, size_t topic_len, const void *data, size_t data_len,
		   void *user)
{
	/* the envelope's union is large: not on that task's stack */
	static onrp_cloud_DownlinkEnvelope env;
	pb_istream_t in = pb_istream_from_buffer(data, data_len);

	(void)topic;
	(void)topic_len;
	(void)user;
	memset(&env, 0, sizeof(env));
	if (!pb_decode(&in, onrp_cloud_DownlinkEnvelope_fields, &env) ||
	    env.which_payload != onrp_cloud_DownlinkEnvelope_diag_command_tag) {
		ESP_LOGW(TAG, "not a DiagCommand: ignored");
		return;
	}
	uint32_t s = env.payload.diag_command.seconds;
	uint32_t iv = env.payload.diag_command.interval_s;

	s = s > SECONDS_MAX ? SECONDS_MAX : s;
	iv = iv < INTERVAL_MIN_S ? INTERVAL_MIN_S : iv > INTERVAL_MAX_S ? INTERVAL_MAX_S : iv;
	esp_timer_stop(s_timer);
	atomic_store(&s_seq, 0);
	if (s == 0) {
		atomic_store(&s_until_us, 0);
		ESP_LOGI(TAG, "the operator: diagnostics off");
		return;
	}
	atomic_store(&s_until_us, esp_timer_get_time() + (int64_t)s * 1000000);
	ESP_LOGI(TAG, "the operator: diagnostics for %u s, every %u s", (unsigned)s, (unsigned)iv);
	esp_timer_start_periodic(s_timer, (uint64_t)iv * 1000000ULL);
	tyBusPublish(DIAG_EVENT_TICK, NULL, 0); /* the first round now */
}

static void subscribe(void)
{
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
	{NULL, DIAG_EVENT_TICK, NULL, on_tick, NULL, NULL, false},
	{NULL, CLOUD_EVENT_ENROLLED, NULL, on_enrolled, NULL, NULL, false},
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("gw_diag", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t gw_diag_init(void)
{
	const esp_timer_create_args_t args = {.callback = &tick_cb, .name = "gw_diag_tick"};

	ESP_ERROR_CHECK(esp_timer_create(&args, &s_timer));
	tyBusSubscribe(&s_sub);
	slip_bridge_on_diag(gw_diag_pub_radio);
	if (identity_is_enrolled()) {
		subscribe(); /* enrolled before this boot: no ENROLLED event */
	}
	return ESP_OK;
}
