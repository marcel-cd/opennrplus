// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* join_store — see join_store.h. The records' place: join_store_part.c;
 * their move out of "nvs": join_store_move.c. */

#include "join_store.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#include "join_store_priv.h"
#include "modules/gw_image/gw_image.h"

static const char *TAG = "join_store";

#define LOOK_AGAIN_MS 10000U /* is the new image's trial over? */

static const char *const NS[JOIN_STORE_SETS] = {JOIN_STORE_NS_REGISTRY, JOIN_STORE_NS_RECORDS};

static SemaphoreHandle_t s_lock; /* the rest */
static enum join_store_at s_at;
static nvs_handle_t s_h[JOIN_STORE_SETS];
static bool s_open;
static bool s_both; /* served from "nvs", and "nodes" holds earlier ones (join_store_both.c) */

static void settle(bool trial)
{
	bool ready;

	s_at = join_store_settle(trial, &ready);
	s_both = ready && (s_at == JOIN_STORE_AT_OLD || s_at == JOIN_STORE_AT_WAITING);
}

/* Under the lock (or before any other task): the handles of the partition
 * the nodes are in. */
static void open_sets(void)
{
	const char *part = s_at == JOIN_STORE_AT_NODES ? JOIN_STORE_NODES : JOIN_STORE_OLD;
	esp_err_t err = ESP_OK;

	if (s_at == JOIN_STORE_AT_DAMAGED) {
		return;
	}
	for (int i = 0; i < JOIN_STORE_SETS && err == ESP_OK; i++) {
		err = nvs_open_from_partition(part, NS[i], NVS_READWRITE, &s_h[i]);
	}
	s_open = err == ESP_OK;
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "the nodes' records in \"%s\": %s", part, esp_err_to_name(err));
	}
}

static void close_sets(void)
{
	for (int i = 0; i < JOIN_STORE_SETS && s_open; i++) {
		nvs_close(s_h[i]);
	}
	s_open = false;
}

esp_err_t join_store_init(void)
{
	s_lock = xSemaphoreCreateMutex();
	if (s_lock == NULL) {
		return ESP_ERR_NO_MEM;
	}
	settle(gw_image_on_trial());
	if (s_at == JOIN_STORE_AT_WAITING) {
		ESP_LOGI(TAG, "the nodes move to their own partition when this image has passed "
			 "its trial");
	}
	open_sets();
	return ESP_OK;
}

uint32_t join_store_wait_ms(void)
{
	return s_at == JOIN_STORE_AT_WAITING ? LOOK_AGAIN_MS : 0U; /* set on the join task only */
}

bool join_store_tick(void)
{
	if (s_at != JOIN_STORE_AT_WAITING || gw_image_on_trial()) {
		return false;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	close_sets();
	settle(false);
	open_sets();
	xSemaphoreGive(s_lock);
	return true;
}

esp_err_t join_store_get(join_store_set_t set, const char *key, void *v, size_t *len)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	esp_err_t err = s_open ? nvs_get_blob(s_h[set], key, v, len) : ESP_ERR_INVALID_STATE;

	xSemaphoreGive(s_lock);
	return err;
}

esp_err_t join_store_get_u32(join_store_set_t set, const char *key, uint32_t *v)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	esp_err_t err = s_open ? nvs_get_u32(s_h[set], key, v) : ESP_ERR_INVALID_STATE;

	xSemaphoreGive(s_lock);
	return err;
}

static esp_err_t commit(join_store_set_t set, esp_err_t err)
{
	return err == ESP_OK ? nvs_commit(s_h[set]) : err;
}

esp_err_t join_store_set(join_store_set_t set, const char *key, const void *v, size_t len)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	esp_err_t err = s_open ? commit(set, nvs_set_blob(s_h[set], key, v, len))
			       : ESP_ERR_INVALID_STATE;

	xSemaphoreGive(s_lock);
	return err;
}

esp_err_t join_store_set_u32(join_store_set_t set, const char *key, uint32_t v)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	esp_err_t err = s_open ? commit(set, nvs_set_u32(s_h[set], key, v)) : ESP_ERR_INVALID_STATE;

	xSemaphoreGive(s_lock);
	return err;
}

/* Under the lock: the node under this key leaves "nodes" too, first. */
static void gone_in_both(const char *key)
{
	join_store_node_t n;
	size_t len = sizeof(n);

	if (nvs_get_blob(s_h[JOIN_STORE_REGISTRY], key, &n, &len) == ESP_OK && len == sizeof(n) &&
	    n.ver == JOIN_STORE_NODE_VER && join_store_both_gone(n.eui64) != ESP_OK) {
		ESP_LOGE(TAG, "a removed node is still among the nodes from before the older "
			 "firmware: remove it again after the next start");
	}
	memset(&n, 0, sizeof(n));
}

esp_err_t join_store_erase(join_store_set_t set, const char *key)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	if (s_open && s_both && set == JOIN_STORE_REGISTRY) {
		gone_in_both(key);
	}
	esp_err_t err = s_open ? commit(set, nvs_erase_key(s_h[set], key)) : ESP_ERR_INVALID_STATE;

	xSemaphoreGive(s_lock);
	return err;
}

/* A damaged "nodes" emptied and in use again. */
static esp_err_t start_anew(void)
{
	esp_err_t err = join_store_part_wipe();

	err = err == ESP_OK ? join_store_mark() : err;
	if (err == ESP_OK) {
		s_at = JOIN_STORE_AT_NODES;
		open_sets();
		ESP_LOGW(TAG, "the nodes' damaged partition is erased and in use again");
	}
	return err;
}

esp_err_t join_store_mend(void)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	esp_err_t err = s_at == JOIN_STORE_AT_DAMAGED	? start_anew()
			: s_at == JOIN_STORE_AT_WAITING ? ESP_ERR_NOT_FINISHED
							: ESP_OK;

	xSemaphoreGive(s_lock);
	return err;
}

void join_store_clear(join_store_set_t set)
{
	esp_err_t err;

	xSemaphoreTake(s_lock, portMAX_DELAY);
	if (s_at == JOIN_STORE_AT_DAMAGED) {
		err = start_anew();
	} else if (s_at == JOIN_STORE_AT_NODES) {
		err = s_open ? commit(set, nvs_erase_all(s_h[set])) : ESP_ERR_INVALID_STATE;
	} else {
		err = s_both ? join_store_both_clear(NS[set]) : ESP_OK;
		err = err == ESP_OK ? join_store_old_erase(NS[set]) : err;
	}
	xSemaphoreGive(s_lock);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "the nodes' records are not erased: %s", esp_err_to_name(err));
	}
}
