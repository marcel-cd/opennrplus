// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_image.c
 * @brief  The host's own update (gw_image.h): its two parts started.
 */
#include "gw_image.h"
#include "gw_image_priv.h"

#include "esp_log.h"

static const char *TAG = "gw_image";

esp_err_t gw_image_init(void)
{
	esp_err_t err = gw_image_trial_init();

	if (err == ESP_OK) err = gw_image_rx_init();
	if (err != ESP_OK) ESP_LOGE(TAG, "not started: %s", esp_err_to_name(err));
	return err;
}
