// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_image_trial.c
 * @brief  A new host image on trial, and the report of one that went back
 *         (rule U1, doc/gateway/update.org, "The trial", "After a
 *         rollback").
 *
 * The bootloader starts an image set by esp_ota_set_boot_partition()
 * with its OTA state PENDING_VERIFY (CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE);
 * a crash or a power cut before it is marked starts the old one. It is
 * good when its radio check passed, the host link is up (the radio
 * answered with this host's link version) and the broker took its
 * session: esp_ota_mark_app_valid_cancel_rollback(). Not within 10 min:
 * the reason into NVS (gw/ota_why), esp_ota_mark_app_invalid_rollback_
 * and_reboot(). A radio check that did not pass gives up as soon as its
 * "trial" event, with what the check found, went to the cloud (2 min at
 * most): it runs only at the start, and the old image cannot say why.
 *
 * The old image finds the other slot invalid
 * (esp_ota_get_last_invalid_partition()) and reports it once: with the
 * reason from NVS, "did not start" when none was written (the key's
 * default); "" in NVS then says it was reported.
 *
 * Both go to the cloud once the broker took the session: a timer looks
 * every 5 s, on the tybus task, while one of them is open.
 */
#include "gw_image_priv.h"
#include "gw_image_head.h"

#include <stdatomic.h>
#include <string.h>

#include "bus/tybus.h"
#include "config/config.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "modules/mqtt/mqtt.h"
#include "modules/radio_image/radio_image.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "gw_image";

#define TICK_US  (5LL * 1000 * 1000)
#define TRIAL_US (10LL * 60 * 1000 * 1000)
#define TELL_US  (2LL * 60 * 1000 * 1000) /* a radio that failed: time to say so */
#define WHY_MAX  16 /* gw/ota_why, config_table.c */

TB_EVENT_NAME(GWIMG, TICK);

static esp_timer_handle_t s_tick;
static int64_t            s_trial_end;
static int64_t            s_tell_end;
static bool               s_trial;      /* on trial, not decided */
static bool               s_trial_said; /* "trial" went to the cloud */
static bool               s_report;     /* a rollback not reported yet */
static char               s_own[GW_IMAGE_TEXT_MAX];   /* this image's version */
static char               s_other[GW_IMAGE_TEXT_MAX]; /* the old one's, or the bad one's */
static char               s_why[WHY_MAX];

bool gw_image_on_trial(void)
{
	esp_ota_img_states_t st;
	const esp_partition_t *running = esp_ota_get_running_partition();

	return running != NULL && esp_ota_get_state_partition(running, &st) == ESP_OK &&
	       st == ESP_OTA_IMG_PENDING_VERIFY;
}

/* What the trial still waits for: its reason when it gives up. */
static const char *missing(void)
{
	slip_bridge_link_info_t link;

	if (!radio_image_passed()) return "radio";
	slip_bridge_link_info(&link);
	if (!link.link_alive || !link.version_known || link.link_version != SLIP_LINK_VERSION) {
		return "host link";
	}
	if (!mqtt_is_connected()) return "cloud";
	return NULL;
}

static void trial_step(void)
{
	const char *why = missing();
	esp_err_t err;

	if (!s_trial_said && mqtt_is_connected() &&
	    gw_image_event_trial(s_own, s_other, radio_image_detail()) == ESP_OK) {
		s_trial_said = true;
	}
	if (why == NULL) {
		s_trial = false;
		err = esp_ota_mark_app_valid_cancel_rollback();
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "image %s not marked good: %s", s_own, esp_err_to_name(err));
			return;
		}
		ESP_LOGI(TAG, "image %s marked good", s_own);
		(void)gw_image_event("good", s_own);
		return;
	}
	if (strcmp(why, "radio") == 0) {
		if (!(s_trial_said && mqtt_all_sent()) && esp_timer_get_time() < s_tell_end) return;
	} else if (esp_timer_get_time() < s_trial_end) {
		return;
	}
	ESP_LOGE(TAG, "image %s fails its trial (%s): back to %s", s_own, why, s_other);
	(void)config_set_str(CFG_GW_OTA_WHY, why);
	err = esp_ota_mark_app_invalid_rollback_and_reboot();
	/* Back here only when there is no image to go back to. */
	ESP_LOGE(TAG, "no image to go back to (%s): this one stays", esp_err_to_name(err));
	s_trial = false;
}

static void on_tick(const TyBusEvent *e)
{
	(void)e;
	if (s_report && mqtt_is_connected() &&
	    gw_image_event_rolled_back(s_other, s_own, s_why) == ESP_OK) {
		(void)config_set_str(CFG_GW_OTA_WHY, "");
		s_report = false;
	}
	if (s_trial) trial_step();
	if (!s_trial && !s_report) (void)esp_timer_stop(s_tick);
}

static void tick_cb(void *arg)
{
	(void)arg;
	tyBusPublish(GWIMG_EVENT_TICK, NULL, 0);
}

static const TyBusStateTableRow kTable[] = {
	{NULL, GWIMG_EVENT_TICK, NULL, on_tick, NULL, NULL, false},
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("gw_image", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

/* The version of the image in @p part, "" when it has none. */
static void version_of(const esp_partition_t *part, char out[GW_IMAGE_TEXT_MAX])
{
	static esp_app_desc_t desc; /* 256 octets: not on the main task's stack */

	out[0] = '\0';
	if (part != NULL && esp_ota_get_partition_description(part, &desc) == ESP_OK) {
		gw_image_text(out, GW_IMAGE_TEXT_MAX, desc.version, sizeof(desc.version));
	}
}

esp_err_t gw_image_trial_init(void)
{
	const esp_timer_create_args_t args = {
		.callback = tick_cb,
		.name     = "gw_image",
	};

	if (esp_timer_create(&args, &s_tick) != ESP_OK) return ESP_ERR_NO_MEM;
	tyBusSubscribe(&s_sub);
	gw_image_text(s_own, sizeof(s_own), esp_app_get_description()->version,
		      sizeof(esp_app_get_description()->version));
	if (gw_image_on_trial()) {
		/* Two OTA slots: the next one is the one it came from. */
		version_of(esp_ota_get_next_update_partition(NULL), s_other);
		s_trial = true;
		s_trial_end = esp_timer_get_time() + TRIAL_US;
		s_tell_end = esp_timer_get_time() + TELL_US;
		ESP_LOGI(TAG, "image %s on trial (from %s), the radio: %s, %s", s_own, s_other,
			 radio_image_result_str(radio_image_result()), radio_image_detail());
	} else if (config_get_str(CFG_GW_OTA_WHY, s_why, sizeof(s_why), NULL) == ESP_OK &&
		   s_why[0] != '\0') {
		const esp_partition_t *bad = esp_ota_get_last_invalid_partition();

		if (bad != NULL) {
			version_of(bad, s_other);
			s_report = true;
			ESP_LOGW(TAG, "image %s went back to %s: %s", s_other, s_own, s_why);
		}
	}
	if (s_trial || s_report) (void)esp_timer_start_periodic(s_tick, TICK_US);
	return ESP_OK;
}
