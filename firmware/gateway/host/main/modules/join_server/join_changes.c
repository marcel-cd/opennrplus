// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The registry's changes, counted (doc/gateway/network-owner.org,
 * Backup): one more at every node admitted and every node removed, in
 * NVS (namespace "join", key "chg"), never back. The backup notes the
 * count of the one downloaded last (modules/backup): the page says how
 * many changes that one lacks. Every change goes to the cloud as well,
 * in the network's state (net_config_state_changed()).
 */

#include <stdatomic.h>

#include "esp_log.h"
#include "nvs.h"

#include "join_priv.h"
#include "join_registry.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "join_registry";

#define NS      "join"
#define KEY_CHG "chg"

static atomic_uint s_changes;

void join_changes_init(void)
{
	nvs_handle_t h;
	uint32_t n = 0;

	if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
		(void)nvs_get_u32(h, KEY_CHG, &n);
		nvs_close(h);
	}
	atomic_store(&s_changes, n);
}

void join_changes_bump(void)
{
	uint32_t n = atomic_fetch_add(&s_changes, 1U) + 1U;
	nvs_handle_t h;
	esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);

	if (err == ESP_OK) {
		err = nvs_set_u32(h, KEY_CHG, n);
		err = err == ESP_OK ? nvs_commit(h) : err;
		nvs_close(h);
	}
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "the count of changes is not stored: %s", esp_err_to_name(err));
	}
	net_config_state_changed();
}

uint32_t join_registry_changes(void)
{
	return atomic_load(&s_changes);
}
