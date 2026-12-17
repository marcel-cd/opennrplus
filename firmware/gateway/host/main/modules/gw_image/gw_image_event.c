// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_image_event.c
 * @brief  What became of a host image, to the cloud: GatewayEvent
 *         TYPE_OTA_PROGRESS on tb/<gw>/gw/event with the JSON of
 *         doc/gateway/update.org, "Events" (gw_image_priv.h).
 *
 * The strings in it are versions made printable without '"' and '\'
 * (gw_image_text()) and this module's own words.
 */
#include "gw_image_priv.h"

#include <stdio.h>

#include "cloud/gw_event.h"

static esp_err_t publish(int n, const char *json, size_t size)
{
	if (n <= 0 || (size_t)n >= size) return ESP_ERR_INVALID_SIZE;
	return gw_event_publish(onrp_cloud_GatewayEvent_Type_TYPE_OTA_PROGRESS, json, (size_t)n);
}

esp_err_t gw_image_event(const char *state, const char *version)
{
	char json[96];
	int n = snprintf(json, sizeof(json), "{\"state\":\"%s\",\"version\":\"%s\"}", state,
			 version);

	return publish(n, json, sizeof(json));
}

esp_err_t gw_image_event_receiving(const char *version, size_t length)
{
	char json[112];
	int n = snprintf(json, sizeof(json),
			 "{\"state\":\"receiving\",\"version\":\"%s\",\"length\":%u}", version,
			 (unsigned)length);

	return publish(n, json, sizeof(json));
}

esp_err_t gw_image_event_refused(const char *version, const char *reason)
{
	char json[128];
	int n = snprintf(json, sizeof(json),
			 "{\"state\":\"refused\",\"version\":\"%s\",\"reason\":\"%s\"}", version,
			 reason);

	return publish(n, json, sizeof(json));
}

esp_err_t gw_image_event_trial(const char *version, const char *from, const char *radio)
{
	char json[224];
	int n = snprintf(json, sizeof(json),
			 "{\"state\":\"trial\",\"version\":\"%s\",\"from\":\"%s\",\"radio\":\"%s\"}",
			 version, from, radio);

	return publish(n, json, sizeof(json));
}

esp_err_t gw_image_event_rolled_back(const char *bad, const char *running, const char *reason)
{
	char json[160];
	int n = snprintf(json, sizeof(json),
			 "{\"state\":\"rolled_back\",\"version\":\"%s\",\"running\":\"%s\","
			 "\"reason\":\"%s\"}",
			 bad, running, reason);

	return publish(n, json, sizeof(json));
}
