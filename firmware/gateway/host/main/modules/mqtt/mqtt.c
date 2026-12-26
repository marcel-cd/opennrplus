// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mqtt.c
 * @brief  esp-mqtt v5 client wired into the tybus: the client, its
 *         state machine and configuration. Subscriptions and the
 *         reassembly of long messages: mqtt_sub.c; publishing: mqtt_pub.c.
 *
 * State machine (internal):
 *
 *     STOPPED ──(NET_UP)───────────> STARTING     (esp_mqtt_client_start)
 *     STARTING ──(MQTT_CONN)──────> CONNECTED    (publish BROKER_CONNECTED)
 *     STARTING ──(NET_DOWN)───────> STOPPED
 *     CONNECTED ──(MQTT_DISCONN)─> STARTING      (publish BROKER_DISCONNECTED)
 *     CONNECTED ──(NET_DOWN)──────> STOPPED      (publish BROKER_DISCONNECTED)
 *     STARTING ──(MQTT_DISCONN)──> STARTING      (publish BROKER_CONNECT_FAILED:
 *                                                 an attempt failed, once each)
 *
 * Identity-aware behaviour (gateway-firmware-contract §3):
 *   - clientId = the code the cloud gave the gateway (identity.h).
 *   - Topic prefix `tb/<id>/...` uses the same value.
 *   - Every PUBLISH carries a v5 user property
 *     `cert-fingerprint=<sha256-hex>` once a cert is on file.
 *
 * URI / username / password come from the config registry. On
 * CONFIG_EVENT_COMMITTED, CLOUD_EVENT_ENROLLED (a certificate, or the
 * broker's new address) or CLOUD_EVENT_FORGOTTEN
 * we re-read everything; if any field changed we tear down + rebuild
 * the esp-mqtt client (none while the gateway has no certificate).
 *
 * Release-build hardening (gateway-firmware-contract §7,
 * CRA Annex I.E.3): plain `mqtt://` URIs are refused at boot — the
 * client init returns NULL and the state machine stays STOPPED.
 */
#include "mqtt.h"
#include "mqtt_priv.h"
#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "config/config.h"
#include "modules/net/net.h"

#include <string.h>
#include <stdio.h>
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "mqtt";

TB_STATE_NAME(MQTT, STOPPED);
TB_STATE_NAME(MQTT, STARTING);
TB_STATE_NAME(MQTT, CONNECTED);

/* Module-private events translating esp-mqtt callbacks into bus events. */
TB_EVENT_NAME(MQTT, CLIENT_CONNECTED);
TB_EVENT_NAME(MQTT, CLIENT_DISCONNECTED);

/* The data of the MQTT_EVENT_CLIENT_DISCONNECTED this file makes itself
 * after it rebuilt the client: tells it from esp-mqtt's (no data). */
static char s_rebuilt;

/* Forward decl: defined alongside the other esp-mqtt glue at the
 * bottom of this file, but referenced from act_on_config_commit when
 * we register the event handler on a freshly-rebuilt client. */
static void on_mqtt_event(void *handler_args, esp_event_base_t base,
                          int32_t id, void *data);

static esp_mqtt_client_handle_t s_client;
static volatile bool            s_connected;

/* Exponential backoff state. esp-mqtt's built-in reconnect is disabled
 * (see network.disable_auto_reconnect below) and we drive retries from
 * a one-shot timer instead. Sequence: 5, 10, 20, 40, 80, 160, 300, 300...
 * (caps at 5 minutes). Resets to 5 s on every successful connect. */
static esp_timer_handle_t s_reconnect_timer;
static int                s_failure_count;

#define BACKOFF_BASE_SEC   5
#define BACKOFF_CAP_SEC    300

static int next_backoff_sec(void)
{
	int sec = BACKOFF_BASE_SEC << s_failure_count;
	if (sec > BACKOFF_CAP_SEC || sec < BACKOFF_BASE_SEC) {
		sec = BACKOFF_CAP_SEC;
	}
	return sec;
}

static void reconnect_cb(void *arg)
{
	if (!s_client) return;
	ESP_LOGI(TAG, "reconnecting (attempt %d after backoff)", s_failure_count + 1);
	esp_mqtt_client_reconnect(s_client);
}

static void schedule_reconnect(void)
{
	int sec = next_backoff_sec();
	ESP_LOGI(TAG, "next reconnect in %d s (failures=%d)", sec, s_failure_count);
	esp_timer_stop(s_reconnect_timer);
	esp_timer_start_once(s_reconnect_timer, (uint64_t)sec * 1000000ULL);
}

static void act_start_client(const TyBusEvent *e)
{
	(void)e;
	if (s_client) {
		ESP_LOGI(TAG, "NET_UP: starting client (uri=%s, clientId=%s)",
		         mqtt_cfg_uri(), mqtt_priv_client_id());
		s_failure_count = 0;
		esp_mqtt_client_start(s_client);
	}
}

static void act_stop_client(const TyBusEvent *e)
{
	(void)e;
	esp_timer_stop(s_reconnect_timer);
	if (s_client) {
		ESP_LOGW(TAG, "NET_DOWN: stopping client");
		esp_mqtt_client_stop(s_client);
	}
	s_failure_count = 0;
	if (s_connected) {
		s_connected = false;
		tyBusPublish(BROKER_EVENT_DISCONNECTED, NULL, 0);
	}
}

static void act_notify_connected(const TyBusEvent *e)
{
	(void)e;
	s_connected = true;
	s_failure_count = 0;
	esp_timer_stop(s_reconnect_timer);
	ESP_LOGI(TAG, "connected (clientId=%s, fp=%s)",
	         mqtt_priv_client_id(), mqtt_cfg_fp());
	tyBusPublish(BROKER_EVENT_CONNECTED, NULL, 0);
}

static void act_notify_disconnected(const TyBusEvent *e)
{
	bool session_ended = s_connected;

	if (s_connected) {
		s_connected = false;
		tyBusPublish(BROKER_EVENT_DISCONNECTED, NULL, 0);
	}
	/* One failed attempt counts once: esp-mqtt reports it twice (the
	 * transport error, then the disconnect), which doubled the pause
	 * twice — 20, 80, 300 s instead of 10, 20, 40 (bench 2026-12-07: back
	 * 60 s late after a broker outage). The second finds the retry
	 * scheduled already. */
	if (esp_timer_is_active(s_reconnect_timer)) {
		return;
	}
	/* An attempt that failed without a session — a handshake the broker
	 * refused, no route — is told too: nobody else would learn that
	 * the broker does not take this gateway (cloud/standing.c). */
	if (!session_ended && e->data != &s_rebuilt) {
		tyBusPublish(BROKER_EVENT_CONNECT_FAILED, NULL, 0);
	}
	/* Schedule next attempt with exponential backoff. */
	schedule_reconnect();
	if (s_failure_count < 30) {
		s_failure_count++;
	}
}

/* Triggered by CONFIG_EVENT_COMMITTED, CLOUD_EVENT_ENROLLED *and*
 * CLOUD_EVENT_FORGOTTEN. Re-read the registry; if any MQTT key or
 * identity-derived field changed, tear down + recreate the client and
 * synthesise a disconnect event so the state machine moves out of
 * CONNECTED. */
static void act_on_config_commit(const TyBusEvent *e)
{
	(void)e;
	if (!mqtt_cfg_load()) {
		ESP_LOGD(TAG, "config commit: mqtt unchanged");
		return;
	}

	ESP_LOGI(TAG, "config/identity changed — rebuilding client "
	              "(uri=%s, clientId=%s, fp=%s)",
	         mqtt_cfg_uri(), mqtt_priv_client_id(), mqtt_cfg_fp());
	bool was_connected = s_connected;

	/* Tear down old client. */
	esp_timer_stop(s_reconnect_timer);
	if (s_client) {
		esp_mqtt_client_stop(s_client);
		esp_mqtt_client_destroy(s_client);
		s_client = NULL;
	}
	s_failure_count = 0;

	/* Build fresh client with the new config. */
	s_client = mqtt_cfg_build_client();
	if (s_client) {
		ESP_ERROR_CHECK(esp_mqtt_client_register_event(
			s_client, ESP_EVENT_ANY_ID, &on_mqtt_event, NULL));
	}

	/* Move the state machine out of CONNECTED if needed. The synthetic
	 * MQTT_EVENT_CLIENT_DISCONNECTED runs act_notify_disconnected,
	 * which would normally publish BROKER_DISCONNECTED — but we
	 * already cleared s_connected by tearing down the client, so the
	 * notify path is a no-op for the bus side. The schedule_reconnect
	 * timer it sets gets stopped immediately below before it can fire
	 * (without a client its callback does nothing). */
	if (was_connected) {
		s_connected = false;
		tyBusPublish(BROKER_EVENT_DISCONNECTED, NULL, 0);
		tyBusPublish(MQTT_EVENT_CLIENT_DISCONNECTED, &s_rebuilt, 0);
	}

	/* No client: the certificate was wiped (CLOUD_EVENT_FORGOTTEN) —
	 * the next CLOUD_EVENT_ENROLLED builds one. Anything else is a
	 * fault: an enrolled gateway whose material does not load. */
	if (!s_client) {
		if (identity_is_enrolled()) {
			ESP_LOGE(TAG, "esp_mqtt_client_init failed during rebuild "
			              "(uri=%s%s)",
			         mqtt_cfg_uri(),
			         mqtt_cfg_mtls_ready() ? "" : " no mTLS material");
		}
		return;
	}

	/* If the network is up, start the new client right away so the
	 * next CLIENT_CONNECTED moves the state machine to CONNECTED. */
	if (net_is_up()) {
		s_failure_count = 0;
		esp_timer_stop(s_reconnect_timer);
		esp_mqtt_client_start(s_client);
	}
}

static const TyBusStateTableRow kMqttTable[] = {
	/*  state                  event                           guard  entry                  next state              exit  stop */
	{ MQTT_STATE_STOPPED,      NET_EVENT_UP,                   NULL,  act_start_client,         MQTT_STATE_STARTING,   NULL, true },
	{ MQTT_STATE_STARTING,     MQTT_EVENT_CLIENT_CONNECTED,    NULL,  act_notify_connected,     MQTT_STATE_CONNECTED,  NULL, true },
	{ MQTT_STATE_CONNECTED,    MQTT_EVENT_CLIENT_DISCONNECTED, NULL,  act_notify_disconnected,  MQTT_STATE_STARTING,   NULL, true },
	/* First-connect-attempt failure: with disable_auto_reconnect=true,
	 * esp-mqtt fires MQTT_EVENT_ERROR (no MQTT_EVENT_DISCONNECTED)
	 * when the initial TLS/TCP handshake times out. on_mqtt_event below
	 * promotes that to a synthetic CLIENT_DISCONNECTED so the state
	 * machine schedules an exponential backoff retry instead of
	 * sitting silent forever. We stay in STARTING — the reconnect_timer
	 * fires esp_mqtt_client_reconnect() which re-runs the connect path. */
	{ MQTT_STATE_STARTING,     MQTT_EVENT_CLIENT_DISCONNECTED, NULL,  act_notify_disconnected,  MQTT_STATE_STARTING,   NULL, true },
	{ MQTT_STATE_STARTING,     NET_EVENT_DOWN,                 NULL,  act_stop_client,          MQTT_STATE_STOPPED,    NULL, true },
	{ MQTT_STATE_CONNECTED,    NET_EVENT_DOWN,                 NULL,  act_stop_client,          MQTT_STATE_STOPPED,    NULL, true },
	/* Config-commit + enrolment reactions run in any state — the action
	 * handles the transition by tearing down the client and posting
	 * MQTT_EVENT_CLIENT_DISCONNECTED for the state machine to follow. */
	{ NULL,                    CONFIG_EVENT_COMMITTED,         NULL,  act_on_config_commit,     NULL,                  NULL, false },
	{ NULL,                    CLOUD_EVENT_ENROLLED,           NULL,  act_on_config_commit,     NULL,                  NULL, false },
	{ NULL,                    CLOUD_EVENT_FORGOTTEN,          NULL,  act_on_config_commit,     NULL,                  NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
	"mqtt", kMqttTable, TB_TABLE_ROW_COUNT(kMqttTable),
	MQTT_STATE_STOPPED);

/* ------------------------------------------------------------------ */
/* esp-mqtt glue                                                       */
/* ------------------------------------------------------------------ */

static void on_mqtt_event(void *handler_args, esp_event_base_t base,
                          int32_t id, void *data)
{
	esp_mqtt_event_handle_t evt = data;
	/* Note: the MQTT_EVENT_* symbols below are esp-mqtt's enum_t values,
	 * NOT our bus events. Bus events are BROKER_EVENT_* / MQTT_EVENT_CLIENT_*
	 * via TB_EVENT_NAME. */
	switch ((esp_mqtt_event_id_t)id) {
	case MQTT_EVENT_CONNECTED:
		tyBusPublish(MQTT_EVENT_CLIENT_CONNECTED, NULL, 0);
		/* (Re-)subscribe every registered downlink topic. Idempotent
		 * at the broker, so duplicates from race-y init are harmless. */
		mqtt_sub_resubscribe_all();
		break;
	case MQTT_EVENT_DISCONNECTED:
		tyBusPublish(MQTT_EVENT_CLIENT_DISCONNECTED, NULL, 0);
		break;
	case MQTT_EVENT_DATA:
		mqtt_sub_on_data(evt);
		break;
	case MQTT_EVENT_ERROR:
		if (evt->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
			ESP_LOGE(TAG, "transport error, errno=%d",
			         evt->error_handle->esp_transport_sock_errno);
		} else {
			ESP_LOGE(TAG, "error type=%d", evt->error_handle->error_type);
		}
		/* esp-mqtt with disable_auto_reconnect=true does NOT fire
		 * MQTT_EVENT_DISCONNECTED on a failed initial connect — only
		 * MQTT_EVENT_ERROR. Promote the error here so the state
		 * machine's STARTING+DISCONNECTED row schedules our
		 * exponential-backoff reconnect. Idempotent if the broker
		 * later also fires DISCONNECTED (the timer is restarted). */
		tyBusPublish(MQTT_EVENT_CLIENT_DISCONNECTED, NULL, 0);
		break;
	default:
		break;
	}
}

esp_err_t mqtt_init(void)
{
	tyBusSubscribe(&s_sub);
	ESP_ERROR_CHECK(mqtt_pub_init());

	const esp_timer_create_args_t targs = {
		.callback = &reconnect_cb,
		.name     = "mqtt_reconnect",
	};
	ESP_ERROR_CHECK(esp_timer_create(&targs, &s_reconnect_timer));

	(void)mqtt_cfg_load();
	s_client = mqtt_cfg_build_client();
	if (s_client) {
		ESP_ERROR_CHECK(esp_mqtt_client_register_event(
			s_client, ESP_EVENT_ANY_ID, &on_mqtt_event, NULL));
		ESP_LOGI(TAG, "initialized v5 (uri=%s, clientId=%s); "
		              "waiting for NET_UP",
		         mqtt_cfg_uri(), mqtt_priv_client_id());
	} else if (!identity_is_enrolled()) {
		/* Deferred — build_client logged the reason. State machine
		 * stays STOPPED until CLOUD_EVENT_ENROLLED arrives. */
	} else {
		/* What is on file makes no client. No reason to stop the
		 * start, which would come here again for ever: the gateway runs
		 * its network, and asks its cloud a minute from now
		 * (cloud/standing.c); a broker in the answer that differs from
		 * the one on file is stored and builds the client. */
		ESP_LOGE(TAG, "esp_mqtt_client_init failed (uri=%s)", mqtt_cfg_uri());
	}
	return ESP_OK;
}

bool mqtt_is_connected(void)
{
	return s_connected;
}

esp_mqtt_client_handle_t mqtt_priv_client(void)
{
	return s_client;
}
