// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   radio_image.c
 * @brief  The host keeps its radio at the image it carries (rule U1,
 *         doc/gateway/update.org, "Its radio"): when the check runs, what
 *         it compares, what it keeps in NVS (radio/img).
 *
 * The image is in the build only when CMake is given one (RADIO_IMAGE,
 * main/CMakeLists.txt): then ONRP_GW_RADIO_IMAGE is defined and the
 * image's octets are between _binary_radio_signed_bin_start and _end.
 */
#include "radio_image.h"
#include "radio_image_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config/config.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "mcuboot_tlv.h"
#include "modules/radio_ctrl/radio_ctrl.h"

static const char *TAG = "radio_image";

static radio_image_result_t s_result = RADIO_IMAGE_NONE_EMBEDDED;
static char                 s_detail[64]; /* radio_image_detail() */

radio_image_result_t radio_image_result(void)
{
	return s_result;
}

const char *radio_image_detail(void)
{
	return s_detail;
}

const char *radio_image_result_str(radio_image_result_t r)
{
	switch (r) {
	case RADIO_IMAGE_NONE_EMBEDDED: return "no radio image in this build";
	case RADIO_IMAGE_SKIPPED:       return "not checked: soft restart, image confirmed before";
	case RADIO_IMAGE_MATCHES:       return "the radio runs this image";
	case RADIO_IMAGE_WRITTEN:       return "the radio got this image";
	case RADIO_IMAGE_NO_BOOTLOADER: return "no MCUboot answered";
	case RADIO_IMAGE_FAILED:        return "failed";
	}
	return "?";
}

#ifdef ONRP_GW_RADIO_IMAGE

extern const uint8_t radio_img_start[] asm("_binary_radio_signed_bin_start");
extern const uint8_t radio_img_end[] asm("_binary_radio_signed_bin_end");

/* A cold start resets the radio anyway; its image is checked then. */
static bool reset_is_cold(esp_reset_reason_t r)
{
	switch (r) {
	case ESP_RST_POWERON:
	case ESP_RST_EXT:
	case ESP_RST_BROWNOUT:
	case ESP_RST_PWR_GLITCH:
	case ESP_RST_UNKNOWN:
		return true;
	default:
		return false;
	}
}

static bool confirmed_before(const uint8_t hash[MCUBOOT_HASH_LEN])
{
	uint8_t last[MCUBOOT_HASH_LEN];
	size_t got = 0;

	return config_get_blob(CFG_RADIO_IMG, last, sizeof(last), &got) == ESP_OK &&
	       got == sizeof(last) && memcmp(last, hash, sizeof(last)) == 0;
}

/* MCUboot's slot 0 against the embedded image; an upload when they
 * differ. */
/* The first octets of two hashes, for the detail. */
static void hashes(const char *what, const smp_answer_t *a, const uint8_t want[MCUBOOT_HASH_LEN])
{
	if (!a->slot0) {
		snprintf(s_detail, sizeof(s_detail), "%s: no image listed", what);
	} else if (!a->slot0_hash) {
		snprintf(s_detail, sizeof(s_detail), "%s: listed without a hash", what);
	} else {
		snprintf(s_detail, sizeof(s_detail), "%s: hash %02x%02x%02x%02x, not %02x%02x%02x%02x",
			 what, a->hash[0], a->hash[1], a->hash[2], a->hash[3], want[0], want[1],
			 want[2], want[3]);
	}
}

static radio_image_result_t run(rimg_t *w, const uint8_t *img, size_t len,
				const uint8_t hash[MCUBOOT_HASH_LEN], const char *version)
{
	const int64_t t0 = esp_timer_get_time();
	smp_answer_t a;

	if (!rimg_poll_list(w, &a)) {
		snprintf(s_detail, sizeof(s_detail), "no answer to the image list");
		return RADIO_IMAGE_NO_BOOTLOADER;
	}
	if (a.slot0_hash && memcmp(a.hash, hash, MCUBOOT_HASH_LEN) == 0) {
		snprintf(s_detail, sizeof(s_detail), "matches");
		return RADIO_IMAGE_MATCHES;
	}
	hashes("before", &a, hash);
	ESP_LOGI(TAG, "%s", s_detail);
	ESP_LOGI(TAG, "the radio has %s%s: uploading %s (%u octets)",
		 a.slot0 ? "image " : "no valid image", a.slot0 ? a.version : "", version,
		 (unsigned)len);
	/* No image confirmed until the new one is: a restart in between, or
	 * the old host after a rollback, checks again. */
	(void)config_erase(CFG_RADIO_IMG);
	if (!rimg_upload(w, img, len, s_detail, sizeof(s_detail))) return RADIO_IMAGE_FAILED;
	if (!rimg_list(w, &a)) {
		snprintf(s_detail, sizeof(s_detail), "after the upload: no answer to the image list");
		ESP_LOGE(TAG, "%s", s_detail);
		return RADIO_IMAGE_FAILED;
	}
	if (!a.slot0_hash || memcmp(a.hash, hash, MCUBOOT_HASH_LEN) != 0) {
		/* bs_list() shows only an image that passes MCUboot's check:
		 * not one signed with another key. */
		hashes("after the upload", &a, hash);
		ESP_LOGE(TAG, "%s", s_detail);
		return RADIO_IMAGE_FAILED;
	}
	snprintf(s_detail, sizeof(s_detail), "written in %u ms",
		 (unsigned)((esp_timer_get_time() - t0) / 1000));
	return RADIO_IMAGE_WRITTEN;
}

esp_err_t radio_image_check(void)
{
	const uint8_t *img = radio_img_start;
	const size_t len = (size_t)(radio_img_end - radio_img_start);
	const int64_t t0 = esp_timer_get_time();
	uint8_t hash[MCUBOOT_HASH_LEN];
	char version[32] = "?";
	rimg_t *w;

	if (mcuboot_image_hash(img, len, hash) != 0) {
		ESP_LOGE(TAG, "the radio image in this build (%u octets) is no MCUboot image",
			 (unsigned)len);
		snprintf(s_detail, sizeof(s_detail), "the build's radio image is no MCUboot image");
		s_result = RADIO_IMAGE_FAILED;
		return ESP_OK;
	}
	(void)mcuboot_image_version(img, len, version, sizeof(version));
	if (!reset_is_cold(esp_reset_reason()) && confirmed_before(hash)) {
		s_result = RADIO_IMAGE_SKIPPED;
		snprintf(s_detail, sizeof(s_detail), "%s", radio_image_result_str(s_result));
		ESP_LOGI(TAG, "radio image %s: %s", version, radio_image_result_str(s_result));
		return ESP_OK;
	}
	w = calloc(1, sizeof(*w));
	if (w == NULL || rimg_uart_open() != ESP_OK) {
		free(w);
		s_result = RADIO_IMAGE_FAILED;
		snprintf(s_detail, sizeof(s_detail), "no UART for the check");
		ESP_LOGE(TAG, "radio image %s: no UART for the check", version);
		return ESP_FAIL;
	}
	smp_rx_reset(&w->rx);
	(void)radio_ctrl_reset_pulse(); /* MCUboot waits 500 ms for a request */
	s_result = run(w, img, len, hash, version);
	if (s_result != RADIO_IMAGE_NO_BOOTLOADER) {
		(void)radio_ctrl_reset_pulse(); /* it stays in recovery until a reset */
	}
	rimg_uart_close();
	free(w);
	if (s_result == RADIO_IMAGE_MATCHES || s_result == RADIO_IMAGE_WRITTEN) {
		(void)config_set_blob(CFG_RADIO_IMG, hash, sizeof(hash));
	}
	if (s_result == RADIO_IMAGE_NO_BOOTLOADER || s_result == RADIO_IMAGE_FAILED) {
		ESP_LOGW(TAG, "radio image %s: %s, %s (%u ms)", version,
			 radio_image_result_str(s_result), s_detail,
			 (unsigned)((esp_timer_get_time() - t0) / 1000));
	} else {
		ESP_LOGI(TAG, "radio image %s: %s, %s (%u ms)", version,
			 radio_image_result_str(s_result), s_detail,
			 (unsigned)((esp_timer_get_time() - t0) / 1000));
	}
	return ESP_OK;
}

#else /* a build without a radio image */

esp_err_t radio_image_check(void)
{
	s_result = RADIO_IMAGE_NONE_EMBEDDED;
	snprintf(s_detail, sizeof(s_detail), "%s", radio_image_result_str(s_result));
	ESP_LOGI(TAG, "%s: the radio is left as it is", radio_image_result_str(s_result));
	return ESP_OK;
}

#endif
