// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   update_ctl.c
 * @brief  The update's control from the cloud to the radio's CDD (7.1c).
 *
 * tb/<gw>/update/control, retained: a DownlinkEnvelope with an
 * UpdateControl (proto/cloud-downlink_001.proto), or empty (none). Checked
 * against TS 103 874-4 Annex A's ranges, encoded as the OTA Control
 * Element and kept in NVS (namespace "update", key "ctl") with the CDD's
 * Application Sequence Number (-5 C.3.2): the host is the master of what
 * the radio announces (rule C2), the number goes up with every change and
 * survives a restart, so a node that stored the old content asks again.
 */
#include "update_priv.h"

#include <string.h>

#include "cloud-downlink_001.pb.h"
#include "esp_log.h"
#include "modules/mqtt/mqtt.h"
#include "nvs.h"
#include "pb_decode.h"

static const char *TAG = "update";

#define CTL_TOPIC "update/control" /* below tb/<gw>/ */
#define NS        "update"
#define KEY       "ctl"

static update_ctl_t s_ctl;

static void encode(const onrp_cloud_UpdateControl *c, uint8_t e[UPDATE_ELEM_LEN])
{
	e[0] = (uint8_t)c->process_id;
	e[1] = (uint8_t)(c->image_id >> 8);
	e[2] = (uint8_t)c->image_id;
	e[3] = (uint8_t)(c->length >> 24);
	e[4] = (uint8_t)(c->length >> 16);
	e[5] = (uint8_t)(c->length >> 8);
	e[6] = (uint8_t)c->length;
	e[7] = (uint8_t)c->action;
	e[8] = (uint8_t)((c->action == 3u ? c->delay_unit : 0u) << 6 |
	                 (c->action == 3u ? c->delay : 0u));
	e[9] = 0; /* no extensions (Table A.2-2) */
}

static bool valid(const onrp_cloud_UpdateControl *c)
{
	return c->process_id <= 0xFFu && c->image_id <= 0xFFFFu && c->action <= 3u &&
	       (c->action != 3u || (c->delay_unit >= 1u && c->delay_unit <= 3u && c->delay <= 63u));
}

static void take(bool set, const uint8_t e[UPDATE_ELEM_LEN])
{
	nvs_handle_t h;

	if (set == s_ctl.set && (!set || memcmp(e, s_ctl.elem, UPDATE_ELEM_LEN) == 0)) {
		return; /* the same again (retained, a reconnect) */
	}
	s_ctl.set = set;
	if (set) memcpy(s_ctl.elem, e, UPDATE_ELEM_LEN);
	s_ctl.seq = (uint8_t)(s_ctl.seq % 255u + 1u); /* 1..255: 0 says none (-5 C.2.1) */
	if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
		(void)nvs_set_blob(h, KEY, &s_ctl, sizeof(s_ctl));
		(void)nvs_commit(h);
		nvs_close(h);
	}
	ESP_LOGI(TAG, "control %s (CDD number %u)", set ? "set" : "none", s_ctl.seq);
	update_link_send_control();
}

/* esp-mqtt task. */
static void on_ctl(const char *topic, size_t topic_len, const void *data, size_t len, void *user)
{
	static onrp_cloud_DownlinkEnvelope env; /* large: not on that task's stack */
	uint8_t e[UPDATE_ELEM_LEN];
	pb_istream_t in = pb_istream_from_buffer(data, len);

	(void)topic;
	(void)topic_len;
	(void)user;
	if (len == 0) {
		take(false, e);
		return;
	}
	memset(&env, 0, sizeof(env));
	if (!pb_decode(&in, onrp_cloud_DownlinkEnvelope_fields, &env) ||
	    env.which_payload != onrp_cloud_DownlinkEnvelope_update_control_tag ||
	    !valid(&env.payload.update_control)) {
		ESP_LOGW(TAG, "not a valid UpdateControl: ignored");
		return;
	}
	encode(&env.payload.update_control, e);
	take(env.payload.update_control.action != 0u, e);
}

void update_ctl_init(void)
{
	nvs_handle_t h;
	size_t n = sizeof(s_ctl);

	if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
		if (nvs_get_blob(h, KEY, &s_ctl, &n) != ESP_OK || n != sizeof(s_ctl)) {
			memset(&s_ctl, 0, sizeof(s_ctl));
		}
		nvs_close(h);
	}
	(void)mqtt_subscribe_tb(CTL_TOPIC, 1, on_ctl, NULL);
}

void update_ctl_get(update_ctl_t *out)
{
	*out = s_ctl;
}

int update_ctl_image(void)
{
	return s_ctl.set ? (int)((s_ctl.elem[1] << 8) | s_ctl.elem[2]) : -1;
}
