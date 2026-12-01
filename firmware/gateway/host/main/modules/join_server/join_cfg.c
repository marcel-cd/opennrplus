// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join.* configuration keys (C2): the stack's defaults with the
 * cloud's NetworkConfig on top, validated like the radio and the node
 * do; an invalid set falls back to the defaults.
 */

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "join_priv.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "join_cfg";

static SemaphoreHandle_t s_lock; /* the static buffer below */

esp_err_t join_cfg_init(void)
{
	if (s_lock == NULL) {
		s_lock = xSemaphoreCreateMutex();
	}
	return s_lock != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

void join_cfg(struct onrp_mac_cfg *c)
{
	static net_config_mac_t mac; /* 1.4 KB: not on a stack */
	const char *why;

	onrp_mac_cfg_defaults(c);
	if (s_lock == NULL) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	if (net_config_mac_get(&mac)) {
		for (uint8_t i = 0; i < mac.count; i++) {
			(void)onrp_mac_cfg_key_set(c, mac.kv[i].key, mac.kv[i].value);
		}
	}
	xSemaphoreGive(s_lock);
	if (onrp_mac_cfg_validate(c, &why) != 0) {
		ESP_LOGW(TAG, "the network's configuration: %s — the defaults", why);
		onrp_mac_cfg_defaults(c);
	}
}
