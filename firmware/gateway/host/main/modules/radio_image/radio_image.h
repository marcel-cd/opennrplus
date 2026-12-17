// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   radio_image.h
 * @brief  The host keeps its radio at the image it carries (rule U1,
 *         doc/gateway/update.org).
 *
 * A host built with the radio's MCUboot image inside checks its radio at
 * the start, before the host link takes the UART: at a cold start and when
 * the embedded image is not the one last confirmed (NVS radio/img). It
 * resets the radio, asks MCUboot's serial recovery for the image's hash
 * and uploads its own copy when they differ. Before an upload the
 * confirmed hash goes from NVS: until the new image is listed, every
 * start checks again (also the old host after a rollback). A host built
 * without one leaves its radio alone.
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

/** What the start's check found. */
typedef enum {
	RADIO_IMAGE_NONE_EMBEDDED, /* a build without a radio image: radio left alone */
	RADIO_IMAGE_SKIPPED,       /* a soft restart with the image confirmed before */
	RADIO_IMAGE_MATCHES,       /* the radio runs the embedded image */
	RADIO_IMAGE_WRITTEN,       /* it got the embedded image now */
	RADIO_IMAGE_NO_BOOTLOADER, /* no MCUboot answered: a radio flashed without one */
	RADIO_IMAGE_FAILED,        /* the upload or its check failed */
} radio_image_result_t;

/**
 * @brief The check, once at the start, before slip_bridge_init(): it
 *        installs the UART's driver for itself and deletes it again.
 *        Blocks: about 1.5 s, an upload about 20 s more.
 * @retval ESP_OK       the check ran (its outcome: radio_image_result())
 * @retval ESP_FAIL     the UART could not be had; the result is FAILED
 */
esp_err_t radio_image_check(void);

/** The outcome of radio_image_check(); NONE_EMBEDDED before it ran. */
radio_image_result_t radio_image_result(void);

/** The outcome in a few words, for the log and the events. */
const char *radio_image_result_str(radio_image_result_t r);

/**
 * @brief What the check found, in a few words with numbers: which step
 *        failed and where ("upload: no answer at 12288", "after the
 *        upload: hash 1a2b3c4d, not 5e6f7a8b"), or what it did ("written
 *        in 18321 ms"). For the log and the new image's trial event, so
 *        an operator learns why a radio did not take its image. "" before
 *        the check ran.
 */
const char *radio_image_detail(void);

/**
 * @brief The radio is as this image wants it: NONE_EMBEDDED, SKIPPED,
 *        MATCHES or WRITTEN. A new image's trial needs it.
 */
static inline bool radio_image_passed(void)
{
	radio_image_result_t r = radio_image_result();

	return r == RADIO_IMAGE_NONE_EMBEDDED || r == RADIO_IMAGE_SKIPPED ||
	       r == RADIO_IMAGE_MATCHES || r == RADIO_IMAGE_WRITTEN;
}
