// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   boot_event.c
 *
 * Topic: tb/<gw>/gw/event (QoS 1) — gateway-event channel,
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
 *
 * More keys say why it restarted: "reset", the chip's own cause
 * ("reason" keeps the cloud's four words), and after a crash "crash",
 * the note the panic handler left (crash_hook.c): what, where, in which
 * task, the callers; with "crash_of", the version that crashed, when it
 * is not the one that runs now (a new image that crashed on trial is
 * reported by the old one: the addresses belong to the new one's build).
 */
#include "boot_event.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "crash_hook.h"
#include "crash_note.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "modules/mqtt/mqtt.h"
#include "sdkconfig.h"

#include "pb_encode.h"
#include "cloud-uplink_001.pb.h"

static const char *TAG = "boot_event";

#define ONRP_MIN_SZ(a, b) ((a) < (b) ? (a) : (b))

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

/* The chip's cause of this start, as it is: "watchdog" above is four of
 * them. */
static const char *reset_name(esp_reset_reason_t r)
{
	switch (r) {
	case ESP_RST_POWERON:    return "poweron";
	case ESP_RST_EXT:        return "pin";
	case ESP_RST_SW:         return "software";
	case ESP_RST_PANIC:      return "panic";
	case ESP_RST_INT_WDT:    return "interrupt watchdog";
	case ESP_RST_TASK_WDT:   return "task watchdog";
	case ESP_RST_WDT:        return "rtc watchdog";
	case ESP_RST_DEEPSLEEP:  return "deep sleep";
	case ESP_RST_BROWNOUT:   return "brownout";
	case ESP_RST_USB:        return "usb";
	case ESP_RST_JTAG:       return "jtag";
	case ESP_RST_PWR_GLITCH: return "power glitch";
	case ESP_RST_CPU_LOCKUP: return "cpu lockup";
	default:                 return "unknown";
	}
}

/* The crash this start follows, taken once when the module starts. */
static struct crash_note s_crash;

/* If the running partition is in PENDING_VERIFY state, this boot is
 * the first one of a new image, on trial (rule U1, gw_image_trial.c).
 * Report reason=ota so the cloud's gateway_audit ties the boot to the
 * update even before the trial ends. */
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

/* The payload's JSON into out[cap]; its length, -1 when it does not fit.
 * After a crash its note takes the room that is left: the line is cut to
 * it (crash_note_text() drops whole addresses), never the JSON. */
static int boot_payload(char *out, size_t cap, const char *reason)
{
	const char *fw = esp_app_get_description()->version;
	char of[CRASH_NOTE_VER];
	char line[CRASH_NOTE_TEXT];
	size_t room;
	int n = snprintf(out, cap, "{\"firmware\":\"%s\",\"reason\":\"%s\",\"reset\":\"%s\"", fw,
			 reason, reset_name(esp_reset_reason()));

	if (n < 0 || n + 2 > (int)cap) return -1;
	if (crash_note_valid(&s_crash)) {
		bool other = crash_note_ver(&s_crash, of, sizeof(of)) > 0 && strcmp(of, fw) != 0;
		/* ,"crash":"..." and, for another image's, ,"crash_of":"..."; then } */
		size_t fixed = sizeof(",\"crash\":\"\"") - 1U +
			       (other ? sizeof(",\"crash_of\":\"\"") - 1U + strlen(of) : 0U) + 1U;

		room = cap - (size_t)n > fixed ? cap - (size_t)n - fixed : 0U;
		if (crash_note_text(&s_crash, line, ONRP_MIN_SZ(room, sizeof(line))) > 0) {
			n += snprintf(&out[n], cap - (size_t)n, ",\"crash\":\"%s\"", line);
			if (other) {
				n += snprintf(&out[n], cap - (size_t)n, ",\"crash_of\":\"%s\"", of);
			}
		}
	}
	n += snprintf(&out[n], cap - (size_t)n, "}");
	return n >= (int)cap ? -1 : n;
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

	(void)identity_get_code(env.gateway_code, sizeof(env.gateway_code));

	env.which_payload = onrp_cloud_UplinkEnvelope_gateway_event_tag;
	onrp_cloud_GatewayEvent *ev = &env.payload.gateway_event;
	ev->type = onrp_cloud_GatewayEvent_Type_TYPE_BOOT;

	/* GatewayEvent.payload is opaque bytes. Cloud stores hex on the
	 * audit row; any future structured decode happens cloud-side
	 * keyed on `type`. We carry the legacy BootPayload JSON shape
	 * verbatim so that decode is a simple UTF-8 → JSON.parse step. */
	int plen = boot_payload((char *)ev->payload.bytes, sizeof(ev->payload.bytes), reason);
	if (plen < 0) {
		ESP_LOGW(TAG, "boot payload overflow");
		return;
	}
	ev->payload.size = (pb_size_t)plen;

	uint8_t buf[320]; /* the payload's 256 and the envelope around it */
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
	if (crash_hook_take(&s_crash)) {
		char line[CRASH_NOTE_TEXT];
		char of[CRASH_NOTE_VER];

		(void)crash_note_text(&s_crash, line, sizeof(line));
		(void)crash_note_ver(&s_crash, of, sizeof(of));
		ESP_LOGW(TAG, "this start follows a crash of %s: %s", of, line);
	}
	tyBusSubscribe(&s_sub);
	ESP_LOGI(TAG, "armed (will fire on first BROKER_CONNECTED)");
	return ESP_OK;
}
