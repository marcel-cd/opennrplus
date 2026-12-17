// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_image_priv.h
 * @brief  The parts of gw_image (gw_image.h): the image from the cloud
 *         (gw_image_rx.c), the trial and the report after a rollback
 *         (gw_image_trial.c), the events (gw_image_event.c).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

/* gw_image_rx.c */
esp_err_t gw_image_rx_init(void);

/* gw_image_trial.c */
esp_err_t gw_image_trial_init(void);
/* A new image's trial is not over: the other slot holds the image to go
 * back to and takes no new one. */
bool gw_image_on_trial(void);

/* gw_image_event.c: GatewayEvent TYPE_OTA_PROGRESS, the JSON of
 * doc/gateway/update.org "Events". Versions as gw_image_text() makes
 * them. ESP_OK once queued for the broker. */
esp_err_t gw_image_event(const char *state, const char *version);
esp_err_t gw_image_event_receiving(const char *version, size_t length);
esp_err_t gw_image_event_refused(const char *version, const char *reason);
/* @p radio: what the radio's check found (radio_image_detail()). */
esp_err_t gw_image_event_trial(const char *version, const char *from, const char *radio);
esp_err_t gw_image_event_rolled_back(const char *bad, const char *running, const char *reason);
