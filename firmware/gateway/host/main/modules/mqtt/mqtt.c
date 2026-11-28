// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mqtt.c
 * @brief  esp-mqtt v5 client wired into the tybus.
 *
 * State machine (internal):
 *
 *     STOPPED ──(NET_UP)───────────> STARTING     (esp_mqtt_client_start)
 *     STARTING ──(MQTT_CONN)──────> CONNECTED    (publish BROKER_CONNECTED)
 *     STARTING ──(NET_DOWN)───────> STOPPED
 *     CONNECTED ──(MQTT_DISCONN)─> STARTING      (publish BROKER_DISCONNECTED)
 *     CONNECTED ──(NET_DOWN)──────> STOPPED      (publish BROKER_DISCONNECTED)
 *
 * Identity-aware behaviour (gateway-firmware-contract §3):
 *   - clientId = identity.serial when enrolled, else CFG_GW_CODE.
 *   - Topic prefix `tb/<id>/...` uses the same value.
 *   - Every PUBLISH carries a v5 user property
 *     `cert-fingerprint=<sha256-hex>` once a cert is on file.
 *
 * URI / username / password come from the config registry. On
 * CONFIG_EVENT_COMMITTED or CLOUD_EVENT_ENROLLED we re-read everything;
 * if any field changed we tear down + rebuild the esp-mqtt client.
 *
 * Release-build hardening (gateway-firmware-contract §7,
 * CRA Annex I.E.3): plain `mqtt://` URIs are refused at boot — the
 * client init returns NULL and the state machine stays STOPPED.
 */
#include "mqtt.h"
#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "config/config.h"
#include "modules/net/net.h"

/* sdkconfig.h pins CONFIG_MQTT_PROTOCOL_5; must come *before* the
 * esp-mqtt headers since they #ifdef on that flag at file scope.
 *
 * Only include `mqtt_client.h` — the v5 extensions come in transitively
 * via its own `#ifdef CONFIG_MQTT_PROTOCOL_5 #include "mqtt5_client.h"`.
 * Including mqtt5_client.h directly hits a circular-include footgun
 * (its guard prevents mqtt_client.h from later re-including it, leaving
 * the v5 types undefined when mqtt_client.h next references them). */
#include "sdkconfig.h"

#include <string.h>
#include <stdio.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "mqtt_client.h"

static const char *TAG = "mqtt";

TB_STATE_NAME(MQTT, STOPPED);
TB_STATE_NAME(MQTT, STARTING);
TB_STATE_NAME(MQTT, CONNECTED);

/* Module-private events translating esp-mqtt callbacks into bus events. */
TB_EVENT_NAME(MQTT, CLIENT_CONNECTED);
TB_EVENT_NAME(MQTT, CLIENT_DISCONNECTED);

/* Forward decl: defined alongside the other esp-mqtt glue at the
 * bottom of this file, but referenced from act_on_config_commit when
 * we register the event handler on a freshly-rebuilt client. */
static void on_mqtt_event(void *handler_args, esp_event_base_t base,
                          int32_t id, void *data);

static esp_mqtt_client_handle_t s_client;
static volatile bool            s_connected;

/* Cached config. Strings sized to the registry's max_size + 1 so we
 * can use pointer fields in the esp-mqtt config struct without copying.
 * s_client_id doubles as the MQTT v5 ClientID and the `tb/<id>/...`
 * topic prefix; see load_config_cache(). */
static char s_uri      [128 + 1];
static char s_user     [64  + 1];
static char s_pass     [64  + 1];
static char s_client_id[32  + 1];   /* identity.serial, else CFG_GW_CODE */
static char s_fp       [64  + 1];   /* cert fingerprint hex, "" pre-enrol */

/* mTLS material loaded from the post-enrol identity bundle. esp-mqtt
 * holds pointers into these buffers for the lifetime of the client,
 * so they live in BSS rather than on the stack / heap. */
static char   s_cert_pem [4096];
static size_t s_cert_pem_len;
static char   s_chain_pem[4096];
static size_t s_chain_pem_len;
static char   s_key_pem  [512];
static size_t s_key_pem_len;

/* MQTT v5 publish property carrying `cert-fingerprint=<hex>`. Built
 * lazily from s_fp; deleted + rebuilt when s_fp changes. */
static mqtt5_user_property_handle_t s_pub_props;

/* ------------------------------------------------------------------ */
/* Topic subscriptions                                                  */
/* ------------------------------------------------------------------ */

/* Static slot table for incoming-PUBLISH subscriptions. Eleven today:
 * project_state_relay, participant_relay, team_relay, flow_relay,
 * assignment_relay (two: assignment + eventack), device_ota_relay,
 * cojp_relay, device_roster, mesh_ota_orchestrator, and ota/orchestrator
 * (gateway self-OTA). 16
 * leaves headroom for the growing downlink surface — the participant/team
 * relays pushed the old 8-slot table over (device_ota + mesh_ota silently
 * lost their SUBSCRIBE: "subscription table full"). */
#define MAX_SUBS 16

/* Subscriptions are registered as a suffix below `tb/<gateway>/` and
 * expanded with the current s_client_id — at registration and again on
 * every MQTT_EVENT_CONNECTED. A re-enrol changes the serial and rebuilds
 * the client, so its first connect subscribes under the new serial (the
 * old subscriptions belonged to the destroyed client's session). Same
 * prefix rule as publish_tb_with_content_type(). */
#define SUB_TOPIC_MAX 96

typedef struct {
	const char         *suffix;
	char                topic[SUB_TOPIC_MAX];  /* expanded filter */
	int                 qos;
	mqtt_data_handler_t handler;
	void               *user;
} sub_slot_t;

static sub_slot_t s_subs[MAX_SUBS];
static int        s_sub_count;

static bool expand_sub(sub_slot_t *s)
{
	int n = snprintf(s->topic, sizeof(s->topic), "tb/%s/%s",
	                 s_client_id, s->suffix);
	if (n < 0 || n >= (int)sizeof(s->topic) || s_client_id[0] == '\0') {
		ESP_LOGE(TAG, "can't build topic tb/%s/%s", s_client_id, s->suffix);
		s->topic[0] = '\0';
		return false;
	}
	return true;
}

/* (Re-)issue every registered SUBSCRIBE against the live client, under
 * the current gateway serial. Called from MQTT_EVENT_CONNECTED so
 * reconnects (and re-enrols) don't lose downlinks. Subscribing twice is
 * idempotent at the broker. */
static void resubscribe_all(void)
{
	if (!s_client) return;
	for (int i = 0; i < s_sub_count; i++) {
		sub_slot_t *s = &s_subs[i];
		if (!expand_sub(s)) continue;
		int msg_id = esp_mqtt_client_subscribe(s_client, s->topic, s->qos);
		if (msg_id < 0) {
			ESP_LOGW(TAG, "subscribe(%s) failed", s->topic);
		} else {
			ESP_LOGI(TAG, "subscribed to %s (qos=%d, msg_id=%d)",
			         s->topic, s->qos, msg_id);
		}
	}
}

/* Match an MQTT topic filter (with `+` single-level wildcard) against
 * a concrete topic. esp-mqtt gives us topic + topic_len (not NUL-
 * terminated).
 *
 *   `+`  matches exactly one topic level (no `/`)
 *   `#`  matches the rest of the topic (only valid at the end)
 *
 * Today we only use `+` (e.g. `tb/<gw>/dev/+/provisioning_cmd`).
 * `#` support is included for symmetry / future use. */
static bool topic_filter_match(const char *filter,
                               const char *topic, size_t topic_len)
{
	size_t fi = 0;
	size_t ti = 0;
	while (filter[fi] != '\0' && ti < topic_len) {
		if (filter[fi] == '+') {
			fi++;  /* past '+' */
			while (ti < topic_len && topic[ti] != '/') ti++;
		} else if (filter[fi] == '#') {
			return filter[fi + 1] == '\0';  /* must be last char */
		} else {
			if (filter[fi] != topic[ti]) return false;
			fi++;
			ti++;
		}
	}
	return filter[fi] == '\0' && ti == topic_len;
}

/* Find the slot whose topic filter matches the incoming PUBLISH. */
static const sub_slot_t *match_sub(const char *topic, size_t topic_len)
{
	for (int i = 0; i < s_sub_count; i++) {
		const sub_slot_t *s = &s_subs[i];
		if (s->topic[0] != '\0' &&
		    topic_filter_match(s->topic, topic, topic_len)) {
			return s;
		}
	}
	return NULL;
}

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

/* ------------------------------------------------------------------ */
/* User-property handle for `cert-fingerprint=<hex>`                    */
/* ------------------------------------------------------------------ */

static void rebuild_user_property(void)
{
	if (s_pub_props) {
		esp_mqtt5_client_delete_user_property(s_pub_props);
		s_pub_props = NULL;
	}
	if (s_fp[0] == '\0') {
		return;
	}
	esp_mqtt5_user_property_item_t items[] = {
		{ .key = "cert-fingerprint", .value = s_fp },
	};
	esp_err_t err = esp_mqtt5_client_set_user_property(
		&s_pub_props, items,
		sizeof(items) / sizeof(items[0]));
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "set_user_property -> %s", esp_err_to_name(err));
		s_pub_props = NULL;
	}
}

/* ------------------------------------------------------------------ */
/* Config cache                                                         */
/* ------------------------------------------------------------------ */

/* Build the post-enrol broker URI from the cloud-issued host:port,
 * applying the optional Kconfig overrides for dev environments where
 * the gateway can't reach the literal name the cloud reports back. */
static void build_enrolled_uri(char *out, size_t out_size)
{
	char host_buf[65];
	(void)identity_get_broker_host(host_buf, sizeof(host_buf));
	uint16_t port = 8883;
	(void)identity_get_broker_port(&port);

	const char *host = host_buf;
	if (strlen(CONFIG_ONRP_BROKER_HOST_OVERRIDE) > 0) {
		host = CONFIG_ONRP_BROKER_HOST_OVERRIDE;
	}
	if (CONFIG_ONRP_BROKER_PORT_OVERRIDE > 0) {
		port = (uint16_t)CONFIG_ONRP_BROKER_PORT_OVERRIDE;
	}
	snprintf(out, out_size, "mqtts://%s:%u", host, port);
}

/* Reload the cert / chain / key blobs from the identity bundle. Called
 * whenever load_config_cache() detects we transitioned to (or out of)
 * the enrolled state — the mTLS material then becomes a fresh input
 * to esp_mqtt_client_init via build_client. */
static void load_mtls_material(void)
{
	s_cert_pem_len = s_chain_pem_len = s_key_pem_len = 0;
	if (!identity_is_enrolled()) {
		return;
	}
	(void)identity_get_cert_pem (s_cert_pem,  sizeof(s_cert_pem),
	                              &s_cert_pem_len);
	(void)identity_get_chain_pem(s_chain_pem, sizeof(s_chain_pem),
	                              &s_chain_pem_len);
	(void)config_get_blob(CFG_CLOUD_PRIV_KEY_PEM,
	                      s_key_pem, sizeof(s_key_pem),
	                      &s_key_pem_len);
}

/* Pull URI / username / password / identity into the static cache.
 * Returns true if anything changed since the last load. */
static bool load_config_cache(void)
{
	char new_uri [sizeof(s_uri)];
	char new_user[sizeof(s_user)];
	char new_pass[sizeof(s_pass)];
	char new_id  [sizeof(s_client_id)];
	char new_fp  [sizeof(s_fp)];

	/* Pre-enrol creds (BLE-provisioned dev path). */
	(void)config_get_str(CFG_MQTT_USERNAME, new_user, sizeof(new_user), NULL);
	(void)config_get_str(CFG_MQTT_PASSWORD, new_pass, sizeof(new_pass), NULL);

	/* ClientID + topic prefix: prefer cloud-issued serial once we're
	 * enrolled; fall back to CFG_GW_CODE for the dev-only path. */
	if (identity_is_enrolled() &&
	    identity_get_serial(new_id, sizeof(new_id)) == ESP_OK &&
	    new_id[0] != '\0') {
		(void)identity_get_cert_fingerprint(new_fp, sizeof(new_fp));
		build_enrolled_uri(new_uri, sizeof(new_uri));
		/* Mosquitto's `use_identity_as_username` derives username
		 * from the cert CN — leave the explicit user/pass blank so
		 * the broker uses the cert path. */
		new_user[0] = '\0';
		new_pass[0] = '\0';
	} else {
		(void)config_get_str(CFG_MQTT_URI, new_uri, sizeof(new_uri), NULL);
		(void)config_get_str(CFG_GW_CODE,  new_id, sizeof(new_id),  NULL);
		new_fp[0] = '\0';
	}

	bool changed = strcmp(new_uri,  s_uri)        != 0 ||
	               strcmp(new_user, s_user)       != 0 ||
	               strcmp(new_pass, s_pass)       != 0 ||
	               strcmp(new_id,   s_client_id)  != 0 ||
	               strcmp(new_fp,   s_fp)         != 0;

	strlcpy(s_uri,       new_uri,  sizeof(s_uri));
	strlcpy(s_user,      new_user, sizeof(s_user));
	strlcpy(s_pass,      new_pass, sizeof(s_pass));
	strlcpy(s_client_id, new_id,   sizeof(s_client_id));
	strlcpy(s_fp,        new_fp,   sizeof(s_fp));

	load_mtls_material();
	rebuild_user_property();
	return changed;
}

/* ------------------------------------------------------------------ */
/* Client lifecycle                                                     */
/* ------------------------------------------------------------------ */

/* True until the gateway has completed enrolment — we deliberately
 * skip esp_mqtt_client_init in that state. Without a real serial
 * (cert CN) and the matching cert/key/chain there's nothing useful
 * to publish; CLOUD_EVENT_ENROLLED triggers a rebuild as soon as
 * gateway_enrol() persists the bundle. */
static bool gateway_not_enrolled(void)
{
	return !identity_is_enrolled();
}

static esp_mqtt_client_handle_t build_client(void)
{
#if CONFIG_ONRP_GW_RELEASE
	/* Release builds refuse plain mqtt:// — only mqtts:// is acceptable.
	 * gateway-firmware-contract §7 / CRA Annex I.E.3. */
	if (strncmp(s_uri, "mqtts://", 8) != 0) {
		ESP_LOGE(TAG,
		         "release build refuses plain MQTT URI \"%s\" "
		         "(see gateway-firmware-contract §7)", s_uri);
		return NULL;
	}
#endif

	if (gateway_not_enrolled()) {
		ESP_LOGI(TAG,
		         "deferring client init: gateway not enrolled yet — "
		         "MQTT will start after gateway_enrol() persists the "
		         "cert bundle (CLOUD_EVENT_ENROLLED triggers a rebuild)");
		return NULL;
	}

	esp_mqtt_client_config_t cfg = {
		.broker = {
			.address = { .uri = s_uri },
		},
		.credentials = {
			/* Empty client_id falls back to esp-mqtt's MAC-derived
			 * default — fine for the brief pre-enrol window. */
			.client_id = (s_client_id[0] != '\0') ? s_client_id : NULL,
			.username  = (s_user[0]      != '\0') ? s_user      : NULL,
			.authentication = {
				.password = (s_pass[0] != '\0') ? s_pass : NULL,
			},
		},
		.session = {
			.keepalive    = 60,
			.protocol_ver = MQTT_PROTOCOL_V_5,
		},
		.network = {
			/* Read/write timeout for individual TLS operations. 5 s
			 * was too tight on a slow-handshake link — manifested as
			 * `errno=119 EINPROGRESS` mid-PINGREQ, with a ~90 s
			 * reconnect cycle (task #28). 15 s is comfortable for
			 * an EC P-256 handshake plus normal TCP retransmissions
			 * while still failing fast enough that our exponential-
			 * backoff timer takes over before the broker's keepalive
			 * grace period (1.5 × keepalive = 90 s) lapses. */
			.timeout_ms = 15000,
			/* WE drive reconnect timing via reconnect_cb(); esp-mqtt
			 * only calls esp_mqtt_client_reconnect() when our timer
			 * fires. Without this the client would also try to
			 * reconnect every 10 s, doubling the load. */
			.disable_auto_reconnect = true,
		},
	};

	/* mTLS material — only present once enrolled. Mosquitto's
	 * `use_identity_as_username` makes the cert CN the MQTT username,
	 * and the ACL `tb/%u/#` pins each gateway to its own topic prefix.
	 * The CA chain we pass for server verification is the same one the
	 * cloud returned in chainPem, since the broker cert is signed by
	 * the same IoT issuing CA as the gateway leaf. */
	if (s_cert_pem_len > 0 && s_chain_pem_len > 0 && s_key_pem_len > 0) {
		cfg.broker.verification.certificate     = s_chain_pem;
		cfg.broker.verification.certificate_len = s_chain_pem_len;
		cfg.credentials.authentication.certificate     = s_cert_pem;
		cfg.credentials.authentication.certificate_len = s_cert_pem_len;
		cfg.credentials.authentication.key             = s_key_pem;
		cfg.credentials.authentication.key_len         = s_key_pem_len;
	}

	return esp_mqtt_client_init(&cfg);
}

static void act_start_client(const TyBusEvent *e)
{
	(void)e;
	if (s_client) {
		ESP_LOGI(TAG, "NET_UP: starting client (uri=%s, clientId=%s)",
		         s_uri, s_client_id);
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
	         s_client_id, s_fp[0] ? s_fp : "(none)");
	tyBusPublish(BROKER_EVENT_CONNECTED, NULL, 0);
}

static void act_notify_disconnected(const TyBusEvent *e)
{
	(void)e;
	if (s_connected) {
		s_connected = false;
		tyBusPublish(BROKER_EVENT_DISCONNECTED, NULL, 0);
	}
	/* Schedule next attempt with exponential backoff. */
	schedule_reconnect();
	if (s_failure_count < 30) {
		s_failure_count++;
	}
}

/* Triggered by CONFIG_EVENT_COMMITTED *and* CLOUD_EVENT_ENROLLED.
 * Re-read the registry; if any MQTT key or identity-derived field
 * changed, tear down + recreate the client and synthesise a disconnect
 * event so the state machine moves out of CONNECTED. */
static void act_on_config_commit(const TyBusEvent *e)
{
	(void)e;
	if (!load_config_cache()) {
		ESP_LOGD(TAG, "config commit: mqtt unchanged");
		return;
	}

	ESP_LOGI(TAG, "config/identity changed — rebuilding client "
	              "(uri=%s, clientId=%s, fp=%s)",
	         s_uri, s_client_id, s_fp[0] ? s_fp : "(none)");
	bool was_connected = s_connected;

	/* Tear down old client. */
	esp_timer_stop(s_reconnect_timer);
	if (s_client) {
		esp_mqtt_client_stop(s_client);
		esp_mqtt_client_destroy(s_client);
		s_client = NULL;
	}
	s_failure_count = 0;

	/* Build fresh client with the new config. NULL is acceptable
	 * here only if we deliberately deferred (mqtts:// without
	 * material yet) — caller is the bus event ENROLLED itself,
	 * which is what was supposed to deliver the material, so log
	 * loudly if that happens. */
	s_client = build_client();
	if (!s_client) {
		ESP_LOGE(TAG, "esp_mqtt_client_init failed during rebuild "
		              "(uri=%s, mtls_material=%d/%d/%d)",
		         s_uri, (int)s_cert_pem_len, (int)s_chain_pem_len,
		         (int)s_key_pem_len);
		return;
	}
	ESP_ERROR_CHECK(esp_mqtt_client_register_event(
		s_client, ESP_EVENT_ANY_ID, &on_mqtt_event, NULL));

	/* Move the state machine out of CONNECTED if needed. The synthetic
	 * MQTT_EVENT_CLIENT_DISCONNECTED runs act_notify_disconnected,
	 * which would normally publish BROKER_DISCONNECTED — but we
	 * already cleared s_connected by tearing down the client, so the
	 * notify path is a no-op for the bus side. The schedule_reconnect
	 * timer it sets gets stopped immediately below before it can fire. */
	if (was_connected) {
		s_connected = false;
		tyBusPublish(BROKER_EVENT_DISCONNECTED, NULL, 0);
		tyBusPublish(MQTT_EVENT_CLIENT_DISCONNECTED, NULL, 0);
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
		resubscribe_all();
		break;
	case MQTT_EVENT_DISCONNECTED:
		tyBusPublish(MQTT_EVENT_CLIENT_DISCONNECTED, NULL, 0);
		break;
	case MQTT_EVENT_DATA: {
		const sub_slot_t *s = match_sub(evt->topic, (size_t)evt->topic_len);
		if (!s) {
			/* Spurious / unrelated PUBLISH (e.g. wildcard mismatch).
			 * Log at debug to keep the noise floor low. */
			ESP_LOGD(TAG, "unmatched PUBLISH on '%.*s' (%d bytes)",
			         evt->topic_len, evt->topic, evt->data_len);
			break;
		}
		s->handler(evt->topic, (size_t)evt->topic_len,
		           evt->data, (size_t)evt->data_len, s->user);
		break;
	}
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

	const esp_timer_create_args_t targs = {
		.callback = &reconnect_cb,
		.name     = "mqtt_reconnect",
	};
	ESP_ERROR_CHECK(esp_timer_create(&targs, &s_reconnect_timer));

	(void)load_config_cache();
	s_client = build_client();
	if (s_client) {
		ESP_ERROR_CHECK(esp_mqtt_client_register_event(
			s_client, ESP_EVENT_ANY_ID, &on_mqtt_event, NULL));
		ESP_LOGI(TAG, "initialized v5 (uri=%s, clientId=%s); "
		              "waiting for NET_UP",
		         s_uri, s_client_id);
	} else if (gateway_not_enrolled()) {
		/* Deferred — build_client logged the reason. State machine
		 * stays STOPPED until CLOUD_EVENT_ENROLLED arrives. */
	} else {
		ESP_LOGE(TAG, "esp_mqtt_client_init failed");
		return ESP_FAIL;
	}
	return ESP_OK;
}

bool mqtt_is_connected(void)
{
	return s_connected;
}

/* Common path for mqtt_publish_tb / mqtt_publish_tb_proto.
 *
 * `content_type` is the MQTT v5 PUBLISH property string; cloud's
 * MqttIngressService routes on it ("application/x-protobuf" vs
 * "application/json"). NULL omits the property — the cloud falls back
 * to its JSON path, matching the no-content-type leg historically. */
static int publish_tb_with_content_type(const char *suffix,
                                        const void *buf, size_t len,
                                        const char *content_type)
{
	if (!s_connected || !s_client) {
		return -1;
	}
	char topic[160];
	int n = snprintf(topic, sizeof(topic), "tb/%s/%s", s_client_id, suffix);
	if (n < 0 || n >= (int)sizeof(topic)) {
		ESP_LOGE(TAG, "topic overflow for suffix=%s", suffix);
		return -1;
	}

	/* esp-mqtt5 publish_property is a one-shot — applies to the very
	 * next publish only, then auto-clears. Always (re)assert it so
	 * cert-fingerprint and content-type both land on the wire. */
	if (s_pub_props || content_type) {
		esp_mqtt5_publish_property_config_t pub_cfg = {
			.user_property = s_pub_props,
			.content_type  = content_type,
		};
		(void)esp_mqtt5_client_set_publish_property(s_client, &pub_cfg);
	}

	/* enqueue, NOT publish: esp_mqtt_client_publish() runs esp_mqtt_write()
	 * — the synchronous esp-tls/mbedTLS socket write — in the *caller's*
	 * task context. On the uplink path the caller is slip_rx (4 KB stack),
	 * which already holds onrp_mesh_Envelope (413 B) + onrp_cloud_Uplink-
	 * Envelope (~560 B) + nanopb decode/encode recursion; the mbedTLS write
	 * on top overflows it. enqueue() only stores into the outbox here and
	 * lets the mqtt task do the TLS write on its own stack — restoring the
	 * non-blocking design mesh_relay.c documents. store=true keeps QoS-1
	 * outbox retransmit; returns >=0 on accept, -2 if the outbox is full. */
	return esp_mqtt_client_enqueue(s_client, topic, buf, (int)len,
	                               /*qos=*/1, /*retain=*/0, /*store=*/true);
}

int mqtt_publish_tb(const char *suffix, const char *json_payload, size_t len)
{
	if (len == 0 && json_payload) {
		len = strlen(json_payload);
	}
	return publish_tb_with_content_type(suffix, json_payload, len,
	                                    "application/json");
}

int mqtt_publish_tb_proto(const char *suffix, const void *buf, size_t len)
{
	return publish_tb_with_content_type(suffix, buf, len,
	                                    "application/x-protobuf");
}

int mqtt_publish_tb_raw(const char *suffix, const void *buf, size_t len)
{
	/* Opaque payloads — OSCORE-wrapped CBOR for CoJP today, possibly
	 * other end-to-end-protected formats later. Content-type tells the
	 * cloud's MqttIngressService to route to the raw / OSCORE handler
	 * rather than the JSON or protobuf decoders. */
	return publish_tb_with_content_type(suffix, buf, len,
	                                    "application/octet-stream");
}

esp_err_t mqtt_subscribe_tb(const char         *suffix,
                            int                 qos,
                            mqtt_data_handler_t handler,
                            void               *user)
{
	if (!suffix || !handler) return ESP_ERR_INVALID_ARG;
	if (s_sub_count >= MAX_SUBS) {
		ESP_LOGE(TAG, "subscription table full (%d) — bump MAX_SUBS",
		         MAX_SUBS);
		return ESP_ERR_NO_MEM;
	}
	sub_slot_t *s = &s_subs[s_sub_count];
	*s = (sub_slot_t){
		.suffix  = suffix,
		.qos     = qos,
		.handler = handler,
		.user    = user,
	};
	bool expanded = expand_sub(s);
	/* Publish the slot only once it is fully written: the esp-mqtt task
	 * scans s_subs on every PUBLISH. */
	s_sub_count++;
	ESP_LOGI(TAG, "registered downlink topic tb/<gw>/%s (qos=%d)",
	         suffix, qos);

	/* If we're already connected, issue the SUBSCRIBE immediately so
	 * the caller doesn't have to wait for the next reconnect. */
	if (expanded && s_connected && s_client) {
		int msg_id = esp_mqtt_client_subscribe(s_client, s->topic, qos);
		if (msg_id < 0) {
			ESP_LOGW(TAG, "immediate subscribe(%s) failed; "
			              "will retry on next reconnect", s->topic);
		}
	}
	return ESP_OK;
}
