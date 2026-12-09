// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   update_rx.c
 * @brief  An update file from the cloud into a slot (plan 7.1c).
 *
 * tb/<gw>/update/file carries the file as it is (TS 103 874-4 4.2, no
 * protobuf: its header says its length and image ID). It comes in pieces
 * (mqtt_subscribe_tb_pieces) and goes to flash as it comes, never whole
 * in RAM; at the end the slot is read back and checked. What became of it
 * goes to the cloud as a gateway event (TYPE_UPDATE_FILE).
 */
#include "update_priv.h"

#include <stdio.h>

#include "cloud/gw_event.h"
#include "esp_log.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "update";

#define FILE_TOPIC "update/file" /* below tb/<gw>/ */

static int  s_slot = -1;
static bool s_ok;

static void report(bool ok, uint16_t image_id, size_t total, const char *why)
{
	char json[128];
	int n = snprintf(json, sizeof(json),
	                 "{\"imageId\":%u,\"length\":%u,\"stored\":%s,\"reason\":\"%s\"}",
	                 (unsigned)image_id, (unsigned)total, ok ? "true" : "false", why);

	if (n > 0 && n < (int)sizeof(json)) {
		(void)gw_event_publish(onrp_cloud_GatewayEvent_Type_TYPE_UPDATE_FILE, json,
		                       (size_t)n);
	}
}

static void on_piece(size_t off, size_t total, const uint8_t *d, size_t len, void *user)
{
	(void)user;
	if (off == 0) {
		s_slot = update_store_begin(total, update_ctl_image());
		s_ok = s_slot >= 0;
		if (!s_ok) {
			ESP_LOGW(TAG, "file of %u octets: no slot (%d)", (unsigned)total, s_slot);
			report(false, 0, total, "no slot");
		}
	}
	if (!s_ok) return;
	if (update_store_write(s_slot, off, d, len) != 0) {
		ESP_LOGW(TAG, "file: write at %u failed", (unsigned)off);
		report(false, 0, total, "write failed");
		s_ok = false;
		return;
	}
	if (off + len == total) {
		update_hdr_t h;
		int err = update_store_finish(s_slot, total, &h);

		if (err == 0) {
			ESP_LOGI(TAG, "file 0x%04x stored, %u octets, slot %d", h.image_id,
			         (unsigned)total, s_slot);
			/* The radio holds the file the control names once it is here. */
			if (h.image_id == update_ctl_image()) update_link_send_control();
		} else {
			ESP_LOGW(TAG, "file of %u octets refused (%d)", (unsigned)total, err);
		}
		report(err == 0, err == 0 ? h.image_id : 0, total,
		       err == 0 ? "" : "not a whole update file");
		s_ok = false;
	}
}

void update_rx_init(void)
{
	(void)mqtt_subscribe_tb_pieces(FILE_TOPIC, 1, on_piece, NULL);
}
