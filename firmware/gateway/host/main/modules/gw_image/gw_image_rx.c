// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_image_rx.c
 * @brief  A host image from the cloud into the other OTA slot (rule U1,
 *         doc/gateway/update.org, "The image from the cloud").
 *
 * tb/<gw>/gw/image carries the image as esptool made it, in pieces
 * (mqtt_subscribe_tb_pieces) on the esp-mqtt task. They go to flash as
 * they come (esp_ota_write(), the slot erased as the writes reach it),
 * never whole in RAM; the first GW_IMAGE_HEAD_LEN octets are held until
 * they say whose image it is. At the end esp_ota_end() checks it (its
 * SHA-256; in a release also its Secure Boot signature), it becomes the
 * boot partition and the host restarts into it once its words went to
 * the broker ("receiving", "stored": mqtt_all_sent()), at most 5 s later.
 *
 * Pieces come one message at a time: a piece at 0 while an image is
 * open means the last one broke off (after a new connection the broker
 * sends a QoS 1 message again from its start), and that one is dropped.
 * A new image is refused as busy while the running one is on trial (the
 * other slot holds the image to go back to) and after one was stored,
 * until the restart.
 */
#include "gw_image_priv.h"
#include "gw_image_head.h"

#include <stdatomic.h>
#include <string.h>

#include "config/config.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "gw_image";

#define IMAGE_TOPIC "gw/image" /* below tb/<gw>/ */
#define LOOK_US     (200 * 1000)      /* whether the events went */
#define RESTART_US  (5 * 1000 * 1000) /* at the latest */

/* gw_image_head.h reads ESP-IDF's layout by its offsets. */
_Static_assert(sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) ==
		       GW_IMAGE_DESC_AT,
	       "the application description follows the image and segment headers");
_Static_assert(GW_IMAGE_DESC_AT + offsetof(esp_app_desc_t, version) == GW_IMAGE_VERSION_AT,
	       "esp_app_desc_t.version");
_Static_assert(GW_IMAGE_DESC_AT + offsetof(esp_app_desc_t, project_name) == GW_IMAGE_PROJECT_AT,
	       "esp_app_desc_t.project_name");

/* The image coming in; the esp-mqtt task's only. */
static struct {
	uint8_t                head[GW_IMAGE_HEAD_LEN];
	size_t                 head_len;
	size_t                 total;
	bool                   open; /* an esp_ota handle */
	bool                   done; /* refused or stored: the rest is not taken */
	esp_ota_handle_t       ota;
	const esp_partition_t *part;
	char                   version[GW_IMAGE_TEXT_MAX];
} s_rx;

static atomic_bool        s_restarting;
static esp_timer_handle_t s_restart;
static int64_t            s_stored_at;

static void restart_cb(void *arg)
{
	(void)arg;
	if (!mqtt_all_sent() && esp_timer_get_time() - s_stored_at < RESTART_US) return;
	esp_restart();
}

static void refuse(const char *reason)
{
	if (s_rx.open) {
		(void)esp_ota_abort(s_rx.ota);
		s_rx.open = false;
	}
	s_rx.done = true;
	ESP_LOGW(TAG, "image %s (%u octets) refused: %s", s_rx.version, (unsigned)s_rx.total,
		 reason);
	(void)gw_image_event_refused(s_rx.version, reason);
}

static void begin(size_t total)
{
	if (s_rx.open) {
		ESP_LOGW(TAG, "image %s broke off: dropped", s_rx.version);
		(void)esp_ota_abort(s_rx.ota);
		s_rx.open = false;
	}
	s_rx.head_len = 0;
	s_rx.total = total;
	s_rx.done = false;
	s_rx.version[0] = '\0';
}

/* The head is in: whose image, whether one may come now, the slot. */
static bool open_slot(void)
{
	esp_err_t err;

	if (gw_image_head_check(s_rx.head, s_rx.head_len, esp_app_get_description()->project_name,
				s_rx.version) != GW_IMAGE_HEAD_OK) {
		refuse("wrong project");
		return false;
	}
	if (atomic_load(&s_restarting) || gw_image_on_trial()) {
		refuse("busy");
		return false;
	}
	s_rx.part = esp_ota_get_next_update_partition(NULL);
	if (s_rx.part == NULL || s_rx.total > s_rx.part->size) {
		refuse("too big");
		return false;
	}
	err = esp_ota_begin(s_rx.part, OTA_WITH_SEQUENTIAL_WRITES, &s_rx.ota);
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "esp_ota_begin: %s", esp_err_to_name(err));
		refuse("write failed");
		return false;
	}
	s_rx.open = true;
	ESP_LOGI(TAG, "image %s, %u octets, into %s", s_rx.version, (unsigned)s_rx.total,
		 s_rx.part->label);
	(void)gw_image_event_receiving(s_rx.version, s_rx.total);
	return true;
}

static bool store(const uint8_t *d, size_t n)
{
	esp_err_t err = esp_ota_write(s_rx.ota, d, n);

	if (err != ESP_OK) {
		ESP_LOGW(TAG, "esp_ota_write: %s", esp_err_to_name(err));
		refuse("write failed");
		return false;
	}
	return true;
}

static void finish(void)
{
	esp_err_t err = esp_ota_end(s_rx.ota);

	s_rx.open = false; /* esp_ota_end() frees the handle whatever it says */
	if (err == ESP_OK) err = esp_ota_set_boot_partition(s_rx.part);
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "image %s: %s", s_rx.version, esp_err_to_name(err));
		refuse("check failed");
		return;
	}
	s_rx.done = true;
	/* Its trial writes its own reason, if any (gw_image_trial.c). */
	(void)config_erase(CFG_GW_OTA_WHY);
	atomic_store(&s_restarting, true);
	ESP_LOGI(TAG, "image %s stored: restarting into it", s_rx.version);
	(void)gw_image_event("stored", s_rx.version);
	s_stored_at = esp_timer_get_time();
	(void)esp_timer_start_periodic(s_restart, LOOK_US);
}

static void on_piece(size_t off, size_t total, const uint8_t *d, size_t len, void *user)
{
	(void)user;
	if (off == 0) begin(total);
	if (s_rx.done) return;
	if (s_rx.head_len < GW_IMAGE_HEAD_LEN) {
		size_t take = GW_IMAGE_HEAD_LEN - s_rx.head_len;

		take = take < len ? take : len;
		memcpy(&s_rx.head[s_rx.head_len], d, take);
		s_rx.head_len += take;
		d += take;
		len -= take;
		off += take;
		if (s_rx.head_len < GW_IMAGE_HEAD_LEN) {
			if (off == total) refuse("wrong project"); /* shorter than a head */
			return;
		}
		if (!open_slot() || !store(s_rx.head, s_rx.head_len)) return;
	}
	if (len > 0 && !store(d, len)) return;
	if (off + len == total) finish();
}

esp_err_t gw_image_rx_init(void)
{
	const esp_timer_create_args_t args = {
		.callback = restart_cb,
		.name     = "gw_image_restart",
	};

	if (esp_timer_create(&args, &s_restart) != ESP_OK) return ESP_ERR_NO_MEM;
	return mqtt_subscribe_tb_pieces(IMAGE_TOPIC, 1, on_piece, NULL);
}
