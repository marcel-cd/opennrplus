// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join.* settings (C2): the stack's defaults with the cloud's
 * MacConfig (NetworkConfig, plan 4.5d-3a) on top, validated like the
 * radio and the node do; an invalid one falls back to the defaults.
 */

#include <errno.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include <onrp/mac/config_pb.h>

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
	/* Not on a stack: 0.4 + 0.7 KB. */
	static net_config_mac_t mac;
	static onrp_cfg_MacConfig m;
	const char *why = "it does not decode";
	int err = 0;

	onrp_mac_cfg_defaults(c);
	if (s_lock == NULL) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	if (net_config_mac_get(&mac) && mac.len > 0) {
		/* Airtime entries: the radio's policies, not the host's — skipped. */
		err = onrp_mac_cfg_pb_decode(mac.pb, mac.len, &m);
		err = err == 0 ? onrp_mac_cfg_from_pb(c, &m) : err;
		why = err == -EBADMSG ? why : "a value out of its type";
	}
	xSemaphoreGive(s_lock);
	if (err < 0) {
		ESP_LOGW(TAG, "the network's configuration: %s — the defaults", why);
		onrp_mac_cfg_defaults(c);
	} else if (onrp_mac_cfg_validate(c, &why) != 0) {
		ESP_LOGW(TAG, "the network's configuration: %s — the defaults", why);
		onrp_mac_cfg_defaults(c);
	}
}
