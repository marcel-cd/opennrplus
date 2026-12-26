// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_image.h
 * @brief  The host's own update (rule U1, doc/gateway/update.org, "The
 *         image from the cloud").
 *
 * A host image from the cloud on tb/<gw>/gw/image goes into the other
 * OTA slot as it comes; checked, the host restarts into it. The new image
 * is on trial (its OTA state PENDING_VERIFY): it marks itself good once
 * its radio check passed (radio_image_passed()), the host link is up and
 * the broker took its session — within 10 min, else it writes why into
 * NVS (gw/ota_why) and goes back to the old image. The old image then
 * reports that once. Every step goes to the cloud as a GatewayEvent
 * TYPE_OTA_PROGRESS with a JSON payload ({"state": …}).
 *
 * Subscribes: tb/<gw>/gw/image (MQTT). The trial and the report run on
 * the tybus task.
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

/**
 * @brief Subscribe to the images and start the trial of a new image (or
 *        the report of one that went back). After radio_image_check():
 *        the trial reads its outcome.
 * @retval ESP_OK
 * @retval ESP_ERR_NO_MEM  no timer or no MQTT subscription slot (the
 *                         subscription table holds 16)
 */
esp_err_t gw_image_init(void);

/**
 * @brief A new image's trial is not over: the other slot holds the image
 *        to go back to. It takes no new one, and nothing that the old
 *        image needs may be changed in the flash. Any task.
 */
bool gw_image_on_trial(void);
