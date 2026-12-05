// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_status.c
 * @brief  Periodic GatewayStatus publisher (protobuf via cloud-uplink_001).
 *
 * State machine:
 *
 *     IDLE    ──(MQTT_CONNECTED)────> RUNNING       (timer on, publish tick)
 *     RUNNING ──(MQTT_DISCONN)─────> IDLE          (timer off)
 *
 * GW_MESH_UPDATE updates the last-known mesh snapshot regardless of state.
 *
 * Wire format: onrp.cloud.UplinkEnvelope{ts, gateway_code,
 * gateway_status: onrp.cloud.GatewayStatus{...}} encoded with nanopb,
 * published with MQTT v5 content-type "application/x-protobuf". The
 * cloud's MqttIngressService routes on content-type and falls back to
 * the legacy JSON shape (GatewayStatusUplink in payloads.ts) when it's
 * absent.
 *
 * The radio's airtime policies (plan 4.7, its last `!A`) go in the first
 * status after connecting and after the radio reported them again;
 * encoded by nanopb callbacks, one policy at a time.
 */
#include "gw_status.h"
#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "config/config.h"

#include <stdatomic.h>
#include <string.h>
#include <time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "modules/join_server/join_server.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_bridge.h"
#include "sdkconfig.h"

#include "pb_encode.h"
#include "cloud-uplink_001.pb.h"

static const char *TAG = "gw_status";

TB_STATE_NAME(GW_STATUS, IDLE);
TB_STATE_NAME(GW_STATUS, RUNNING);

static _Atomic int s_node_count = 0;
static _Atomic int s_mesh_depth = 0;
static esp_timer_handle_t s_tick_timer;

/* tybus task only: the policies of this status and the report (its gen)
 * the cloud has from this connection, 0 none. */
static slip_airtime_policy_t s_pol[SLIP_AIRTIME_MAX];
static unsigned s_pol_n;
static uint32_t s_airtime_sent;

/* ------------------------------------------------------------------ */
/* Airtime policies (plan 4.7)                                         */
/* ------------------------------------------------------------------ */

static bool enc_policies(pb_ostream_t *s, const pb_field_t *f, void *const *arg)
{
	(void)arg;
	for (unsigned i = 0; i < s_pol_n; i++) {
		const slip_airtime_policy_t *p = &s_pol[i];
		onrp_cloud_AirtimePolicy m = onrp_cloud_AirtimePolicy_init_zero;

		m.id = p->id;
		strlcpy(m.name, p->name, sizeof(m.name));
		strlcpy(m.label, p->label, sizeof(m.label));
		m.tunable = p->tunable;
		m.repetition = p->repetition;
		m.length = p->length;
		m.listen_every = p->listen_every;
		m.always_listen = p->always_listen;
		if (!pb_encode_tag_for_field(s, f) ||
		    !pb_encode_submessage(s, onrp_cloud_AirtimePolicy_fields, &m)) {
			return false;
		}
	}
	return true;
}

static bool enc_airtime(pb_ostream_t *s, const pb_field_t *f, void *const *arg)
{
	onrp_cloud_AirtimePolicies m = onrp_cloud_AirtimePolicies_init_zero;

	(void)arg;
	m.policies.funcs.encode = enc_policies;
	return pb_encode_tag_for_field(s, f) &&
	       pb_encode_submessage(s, onrp_cloud_AirtimePolicies_fields, &m);
}

/* ------------------------------------------------------------------ */
/* Payload builder                                                     */
/* ------------------------------------------------------------------ */

/* Post-enrol the gateway_code in the payload must match the topic
 * prefix / cert CN (see gateway-firmware-contract §3.3 + §4.1).
 * Cloud ingress drops frames where they disagree. Fall back to
 * CFG_GW_CODE only on the dev pre-enrol path. */
static void resolve_gateway_code(char *out, size_t out_sz)
{
	if (identity_is_enrolled() &&
	    identity_get_serial(out, out_sz) == ESP_OK &&
	    out[0] != '\0') {
		return;
	}
	(void)config_get_str(CFG_GW_CODE, out, out_sz, NULL);
}

/* Encode a onrp.cloud.UplinkEnvelope carrying a GatewayStatus payload
 * into `buf`; *airtime: the report it carries, 0 none. Returns the
 * encoded length, or 0 on failure. */
static size_t build_status_proto(uint8_t *buf, size_t buf_sz, uint32_t *airtime)
{
	onrp_cloud_UplinkEnvelope env = onrp_cloud_UplinkEnvelope_init_zero;

	/* ts — gateway wall-clock at publish time. NTP-synced via
	 * time_sync; pre-sync the Unix epoch is 1970 and the cloud will
	 * see frames with implausible timestamps. That's acceptable for
	 * the dev path; release builds gate publish on TIME_SYNCED. */
	time_t now = 0;
	time(&now);
	env.has_ts = true;
	env.ts.seconds = (int64_t)now;
	env.ts.nanos   = 0;

	resolve_gateway_code(env.gateway_code, sizeof(env.gateway_code));

	env.which_payload = onrp_cloud_UplinkEnvelope_gateway_status_tag;
	onrp_cloud_GatewayStatus *st = &env.payload.gateway_status;

	strncpy(st->firmware, CONFIG_ONRP_GW_FIRMWARE_VERSION,
	        sizeof(st->firmware) - 1);
	st->uptime_sec = (uint32_t)(esp_timer_get_time() / 1000000);
	st->node_count = (uint32_t)atomic_load(&s_node_count);
	st->mesh_depth = (uint32_t)atomic_load(&s_mesh_depth);
	st->hw_model   = CONFIG_ONRP_GW_HW_MODEL;   /* 0 = unset; see Kconfig */

	char region[sizeof(st->region)];
	(void)config_get_str(CFG_GW_REGION, region, sizeof(region), NULL);
	if (region[0] != '\0') {
		st->has_region = true;
		strncpy(st->region, region, sizeof(st->region) - 1);
	}

	/* Radio firmware from its `!V`; empty = "unknown" for the cloud
	 * (before the first `!V` and right after a supervision reset). */
	slip_bridge_radio_fw_version(st->radio_firmware,
	                             sizeof(st->radio_firmware));

	/* Joining at this gateway (plan 3.4d2), for the operator's UI. */
	uint8_t how = 0;
	join_server_joining(&st->joining_left_s, &how);
	st->joining_how = (onrp_cloud_JoinNode_How)how;

	/* The airtime policies: new to the cloud on this connection. */
	uint32_t gen = 0;

	s_pol_n = slip_bridge_airtime(s_pol, &gen);
	*airtime = 0;
	if (s_pol_n > 0 && gen != s_airtime_sent) {
		st->airtime.funcs.encode = enc_airtime;
		*airtime = gen;
	}

	pb_ostream_t stream = pb_ostream_from_buffer(buf, buf_sz);
	if (!pb_encode(&stream, onrp_cloud_UplinkEnvelope_fields, &env)) {
		ESP_LOGW(TAG, "UplinkEnvelope encode failed: %s",
		         PB_GET_ERROR(&stream));
		return 0;
	}
	return stream.bytes_written;
}

/* ------------------------------------------------------------------ */
/* Timer callback. Runs in the esp_timer thread; publishes a bus TICK   */
/* so the real work happens in the tybus scheduler task.                */
/* ------------------------------------------------------------------ */

static void tick_cb(void *arg)
{
	tyBusPublish(GW_EVENT_TICK, NULL, 0);
}

/* ------------------------------------------------------------------ */
/* State-table actions                                                 */
/* ------------------------------------------------------------------ */

static void act_start(const TyBusEvent *e)
{
	(void)e;
	uint64_t period_us = (uint64_t)CONFIG_ONRP_GW_GATEWAY_STATUS_PERIOD_SEC * 1000000ULL;
	esp_timer_start_periodic(s_tick_timer, period_us);
	ESP_LOGI(TAG, "running (period %d s)", CONFIG_ONRP_GW_GATEWAY_STATUS_PERIOD_SEC);
	s_airtime_sent = 0; /* the policies again on this connection */
	/* Send one immediately so the cloud sees us promptly. */
	tyBusPublish(GW_EVENT_TICK, NULL, 0);
}

static void act_stop(const TyBusEvent *e)
{
	(void)e;
	esp_timer_stop(s_tick_timer);
	ESP_LOGI(TAG, "idle");
}

static void act_publish(const TyBusEvent *e)
{
	(void)e;
	/* UplinkEnvelope{ts, gateway_code, GatewayStatus{...}} fits in
	 * comfortably under 128 B at typical field lengths, 192 with a long
	 * git-describe firmware string + region label; the airtime policies
	 * add up to 8 × 62 (plan 4.7). Not on the tybus stack. */
	static uint8_t buf[192 + 8 * 62];
	uint32_t airtime = 0;
	size_t n = build_status_proto(buf, sizeof(buf), &airtime);
	if (n == 0) {
		return;
	}
	int id = mqtt_publish_tb_proto("gw/status", buf, n);
	if (id >= 0) {
		if (airtime != 0) {
			s_airtime_sent = airtime;
		}
		ESP_LOGI(TAG, "published gw/status proto (id=%d, %u B%s)",
		         id, (unsigned)n, airtime != 0 ? ", airtime policies" : "");
	} else {
		ESP_LOGW(TAG, "publish failed");
	}
}

static void act_update_mesh(const TyBusEvent *e)
{
	if (!e || !e->data || e->dataLen != sizeof(mesh_snapshot_t)) {
		return;
	}
	const mesh_snapshot_t *snap = e->data;
	atomic_store(&s_node_count, snap->node_count);
	atomic_store(&s_mesh_depth, snap->mesh_depth);
}

static const TyBusStateTableRow kTable[] = {
	{ GW_STATUS_STATE_IDLE,    BROKER_EVENT_CONNECTED,    NULL, act_start,        GW_STATUS_STATE_RUNNING, NULL, true  },
	{ GW_STATUS_STATE_RUNNING, BROKER_EVENT_DISCONNECTED, NULL, act_stop,         GW_STATUS_STATE_IDLE,    NULL, true  },
	{ GW_STATUS_STATE_RUNNING, GW_EVENT_TICK,           NULL, act_publish,      NULL,                    NULL, true  },
	{ GW_STATUS_STATE_RUNNING, SLIP_EVENT_RADIO_RESET,  NULL, act_publish,      NULL,                    NULL, true  },
	{ GW_STATUS_STATE_RUNNING, JOIN_EVENT_WINDOW,       NULL, act_publish,      NULL,                    NULL, true  },
	{ NULL,                    GW_EVENT_MESH_UPDATE,    NULL, act_update_mesh,  NULL,                    NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
	"gw_status", kTable, TB_TABLE_ROW_COUNT(kTable),
	GW_STATUS_STATE_IDLE);

esp_err_t gw_status_init(void)
{
	const esp_timer_create_args_t args = {
		.callback = &tick_cb,
		.name     = "gw_status_tick",
	};
	ESP_ERROR_CHECK(esp_timer_create(&args, &s_tick_timer));
	tyBusSubscribe(&s_sub);
	ESP_LOGI(TAG, "initialized");
	return ESP_OK;
}
