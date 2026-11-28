// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   boot_event.c
 *
 * Topic: tb/<serial>/gw/event (QoS 1) — gateway-event channel,
 * separate from dev/<eui64hex>/event. Cloud ingest persists as
 * gateway_audit rows.
 *
 * Wire format: onrp.cloud.UplinkEnvelope{ts, gateway_code,
 * gateway_event: GatewayEvent{type=TYPE_BOOT, payload=<bytes>}}.
 * Content-type "application/x-protobuf".
 *
 * The cloud's GatewayEvent.payload is opaque bytes (cloud-uplink_001
 * §"Critical do-nots": don't bake a sub-schema in). Cloud stores it
 * as hex on the audit row and parses per-`type` at consumption time.
 * We carry the legacy {firmware, reason} shape as a JSON string
 * inside the bytes so any future cloud-side decode keeps working
 * against a zod BootPayload validator, minus `ts` which now lives in
 * the outer UplinkEnvelope.
 */
#include "boot_event.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "config/config.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "modules/mqtt/mqtt.h"
#include "sdkconfig.h"

#include "pb_encode.h"
#include "cloud-uplink_001.pb.h"

static const char *TAG = "boot_event";

/* esp_reset_reason() → BootPayload.reason. The cloud schema only
 * accepts the four enum values below; we collapse esp's wider taxonomy
 * onto them. */
static const char *map_reset_reason(esp_reset_reason_t r)
{
	switch (r) {
	case ESP_RST_POWERON:
	case ESP_RST_BROWNOUT:
		return "poweron";
	case ESP_RST_TASK_WDT:
	case ESP_RST_INT_WDT:
	case ESP_RST_WDT:
	case ESP_RST_PANIC:
		return "watchdog";
	case ESP_RST_SW:
	case ESP_RST_USB:
	case ESP_RST_JTAG:
	default:
		return "reset";
	}
}

/* If the running partition is in PENDING_VERIFY state, this boot is
 * the first one after a successful OTA flash — the commit guard
 * (#37) is about to run its self-test. Report reason=ota so the
 * cloud's gateway_audit can correlate the boot with the OTA rollout
 * even before the commit completes. */
static bool boot_is_post_ota(void)
{
	const esp_partition_t *running = esp_ota_get_running_partition();
	if (!running) return false;
	esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
	if (esp_ota_get_state_partition(running, &state) != ESP_OK) {
		return false;
	}
	return state == ESP_OTA_IMG_PENDING_VERIFY;
}

static void resolve_gateway_code(char *out, size_t out_sz)
{
	if (identity_is_enrolled() &&
	    identity_get_serial(out, out_sz) == ESP_OK &&
	    out[0] != '\0') {
		return;
	}
	(void)config_get_str(CFG_GW_CODE, out, out_sz, NULL);
}

static void publish_boot_event(void)
{
	const char *reason = boot_is_post_ota()
	                         ? "ota"
	                         : map_reset_reason(esp_reset_reason());

	onrp_cloud_UplinkEnvelope env = onrp_cloud_UplinkEnvelope_init_zero;

	time_t now = 0;
	time(&now);
	env.has_ts = true;
	env.ts.seconds = (int64_t)now;
	env.ts.nanos   = 0;

	resolve_gateway_code(env.gateway_code, sizeof(env.gateway_code));

	env.which_payload = onrp_cloud_UplinkEnvelope_gateway_event_tag;
	onrp_cloud_GatewayEvent *ev = &env.payload.gateway_event;
	ev->type = onrp_cloud_GatewayEvent_Type_TYPE_BOOT;

	/* GatewayEvent.payload is opaque bytes. Cloud stores hex on the
	 * audit row; any future structured decode happens cloud-side
	 * keyed on `type`. We carry the legacy BootPayload JSON shape
	 * verbatim so that decode is a simple UTF-8 → JSON.parse step. */
	int plen = snprintf((char *)ev->payload.bytes, sizeof(ev->payload.bytes),
		"{\"firmware\":\"%s\",\"reason\":\"%s\"}",
		CONFIG_ONRP_GW_FIRMWARE_VERSION, reason);
	if (plen < 0 || plen >= (int)sizeof(ev->payload.bytes)) {
		ESP_LOGW(TAG, "boot payload overflow");
		return;
	}
	ev->payload.size = (pb_size_t)plen;

	uint8_t buf[192];
	pb_ostream_t stream = pb_ostream_from_buffer(buf, sizeof(buf));
	if (!pb_encode(&stream, onrp_cloud_UplinkEnvelope_fields, &env)) {
		ESP_LOGW(TAG, "UplinkEnvelope encode failed: %s",
		         PB_GET_ERROR(&stream));
		return;
	}

	int id = mqtt_publish_tb_proto("gw/event", buf, stream.bytes_written);
	if (id >= 0) {
		ESP_LOGI(TAG, "boot event published proto (id=%d, reason=%s, %u B)",
		         id, reason, (unsigned)stream.bytes_written);
	} else {
		ESP_LOGW(TAG, "boot event publish failed");
	}
}

/* Fire the boot event only after BOTH the broker session is up AND
 * SNTP has corrected the clock — otherwise the `ts` field is whatever
 * stale value the RTC slow memory carried across the USB-driven reset
 * (or 1970 on a cold boot). The `s_fired` latch makes this once-per-
 * boot regardless of which event arrives last. */
static bool s_broker_up = false;
static bool s_time_ok   = false;
static bool s_fired     = false;

static void try_fire(void)
{
	if (s_fired || !s_broker_up || !s_time_ok) return;
	s_fired = true;
	publish_boot_event();
}

static void act_on_broker_connected(const TyBusEvent *e)
{
	(void)e;
	s_broker_up = true;
	try_fire();
}

static void act_on_time_synced(const TyBusEvent *e)
{
	(void)e;
	s_time_ok = true;
	try_fire();
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, BROKER_EVENT_CONNECTED, NULL, act_on_broker_connected,
	  NULL, NULL, false },
	{ NULL, TIME_EVENT_SYNCED,      NULL, act_on_time_synced,
	  NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
	"boot_event", kTable, TB_TABLE_ROW_COUNT(kTable),
	NULL);

esp_err_t boot_event_init(void)
{
	tyBusSubscribe(&s_sub);
	ESP_LOGI(TAG, "armed (will fire on first BROKER_CONNECTED)");
	return ESP_OK;
}
