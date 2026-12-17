// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file mesh_result.c
 * @brief What became of a message to a node (link version 14,
 *        doc/gateway/host-link.org): the cloud gave its command a
 *        reference (DeviceCommandFrame.ref), the host sends it to the
 *        radio as a `Q` frame under a number of its own, and the radio's
 *        `R` frame — delivered or not — goes to the cloud as a
 *        DeviceCommandResult on tb/<gw>/dev/<eui64>/sent.
 *
 * The messages waiting for their `R`: PENDING at a time (the radio takes
 * a handful); one more pushes the oldest out, which is then told as not
 * delivered. Kept like a node's own message while the broker is away.
 */

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "cloud-uplink_001.pb.h"
#include "pb_encode.h"

#include "cloud/identity.h"
#include "mesh_relay.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "mesh_result";

#define RESULT_TAG 'R'
#define PENDING    16U

struct pending {
	uint16_t link_ref; /* 0: free */
	uint32_t cloud_ref;
	uint8_t eui64[8];
	uint32_t order; /* the lowest is the oldest */
};

static struct pending s_p[PENDING];
static SemaphoreHandle_t s_lock;
static uint16_t s_next = 1;
static uint32_t s_order;

void mesh_result_now(const uint8_t eui64[8], uint32_t cloud_ref, bool delivered)
{
	onrp_cloud_UplinkEnvelope env = onrp_cloud_UplinkEnvelope_init_zero;
	uint8_t buf[64];
	char suffix[40];
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));

	(void)identity_get_code(env.gateway_code, sizeof(env.gateway_code));
	env.which_payload = onrp_cloud_UplinkEnvelope_command_result_tag;
	env.payload.command_result.ref = cloud_ref;
	env.payload.command_result.delivered = delivered;
	(void)snprintf(suffix, sizeof(suffix), "dev/%02x%02x%02x%02x%02x%02x%02x%02x/sent", eui64[0],
		       eui64[1], eui64[2], eui64[3], eui64[4], eui64[5], eui64[6], eui64[7]);
	if (!pb_encode(&out, onrp_cloud_UplinkEnvelope_fields, &env) ||
	    mqtt_publish_tb_proto_kept(suffix, buf, out.bytes_written) < 0) {
		ESP_LOGW(TAG, "message %u: its result not told to the cloud", (unsigned)cloud_ref);
		return;
	}
	ESP_LOGI(TAG, "message %u to %s: %s", (unsigned)cloud_ref, &suffix[4],
		 delivered ? "delivered" : "not delivered");
}

uint16_t mesh_result_expect(const uint8_t eui64[8], uint32_t cloud_ref)
{
	struct pending *slot = &s_p[0], lost = {0};
	uint16_t ref;

	if (s_lock == NULL) {
		return 0;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	for (size_t i = 0; i < PENDING; i++) {
		if (s_p[i].link_ref == 0U) {
			slot = &s_p[i];
			break;
		}
		if (s_p[i].order < slot->order) {
			slot = &s_p[i];
		}
	}
	if (slot->link_ref != 0U) {
		lost = *slot; /* its `R` never came: pushed out */
	}
	ref = s_next;
	s_next = (uint16_t)(s_next == UINT16_MAX ? 1U : s_next + 1U);
	*slot = (struct pending){.link_ref = ref, .cloud_ref = cloud_ref, .order = ++s_order};
	memcpy(slot->eui64, eui64, sizeof(slot->eui64));
	xSemaphoreGive(s_lock);
	if (lost.link_ref != 0U) {
		mesh_result_now(lost.eui64, lost.cloud_ref, false);
	}
	return ref;
}

/* `R`: reference (2 LE), delivered (1). slip_rx task. */
static void on_result(const uint8_t *buf, size_t len, void *user)
{
	struct pending got = {0};
	uint16_t ref;

	(void)user;
	if (len < 3U) {
		ESP_LOGW(TAG, "drop runt R frame: len=%u", (unsigned)len);
		return;
	}
	ref = (uint16_t)(buf[0] | ((uint16_t)buf[1] << 8));
	xSemaphoreTake(s_lock, portMAX_DELAY);
	for (size_t i = 0; i < PENDING; i++) {
		if (s_p[i].link_ref == ref && ref != 0U) {
			got = s_p[i];
			s_p[i].link_ref = 0;
		}
	}
	xSemaphoreGive(s_lock);
	if (got.link_ref == 0U) {
		ESP_LOGW(TAG, "R for %u: no message waits under that number", ref);
		return;
	}
	mesh_result_now(got.eui64, got.cloud_ref, buf[2] != 0U);
}

void mesh_result_init(void)
{
	s_lock = xSemaphoreCreateMutex();
	if (s_lock == NULL ||
	    slip_bridge_register_app_handler(RESULT_TAG, on_result, NULL) != ESP_OK) {
		ESP_LOGE(TAG, "no results of messages to nodes: not set up");
	}
}
