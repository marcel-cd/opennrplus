// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   config.c
 * @brief  Typed config registry implementation: reads, writes, erase,
 *         dump. The key table: config_table.c.
 */
#include "config.h"
#include "bus/events.h"
#include "bus/tybus.h"

#include <string.h>
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

static const char *TAG = "config";

/* ------------------------------------------------------------------ */
/* Read                                                                 */
/* ------------------------------------------------------------------ */

static esp_err_t copy_default_str(const config_descriptor_t *d,
                                  char *out, size_t out_size, size_t *written)
{
	const char *def = d->default_str ? d->default_str : "";
	size_t len = strlen(def);
	if (len + 1 > out_size) {
		return ESP_ERR_INVALID_SIZE;
	}
	memcpy(out, def, len + 1);
	if (written) *written = len;
	return ESP_OK;
}

esp_err_t config_get_str(config_key_t key, char *out, size_t out_size,
                         size_t *written)
{
	const config_descriptor_t *d = config_descriptor_for(key);
	if (!d || d->type != CFG_TYPE_STR || !out || out_size == 0) {
		return ESP_ERR_INVALID_ARG;
	}
	nvs_handle_t h;
	esp_err_t err = nvs_open(d->ns, NVS_READONLY, &h);
	if (err == ESP_OK) {
		size_t sz = out_size;
		err = nvs_get_str(h, d->nvs_key, out, &sz);
		nvs_close(h);
		if (err == ESP_OK) {
			/* nvs_get_str writes including the NUL; sz is total length. */
			if (written) *written = (sz > 0) ? sz - 1 : 0;
			return ESP_OK;
		}
		if (err != ESP_ERR_NVS_NOT_FOUND) {
			return err;
		}
		/* Fall through to default. */
	} else if (err != ESP_ERR_NVS_NOT_FOUND) {
		ESP_LOGW(TAG, "nvs_open(%s) -> %s", d->ns, esp_err_to_name(err));
		/* Still try the default. */
	}
	return copy_default_str(d, out, out_size, written);
}

esp_err_t config_get_bool(config_key_t key, bool *out)
{
	const config_descriptor_t *d = config_descriptor_for(key);
	if (!d || d->type != CFG_TYPE_BOOL || !out) {
		return ESP_ERR_INVALID_ARG;
	}
	nvs_handle_t h;
	esp_err_t err = nvs_open(d->ns, NVS_READONLY, &h);
	if (err == ESP_OK) {
		uint8_t v;
		err = nvs_get_u8(h, d->nvs_key, &v);
		nvs_close(h);
		if (err == ESP_OK) {
			*out = (v != 0);
			return ESP_OK;
		}
		if (err != ESP_ERR_NVS_NOT_FOUND) return err;
	} else if (err != ESP_ERR_NVS_NOT_FOUND) {
		ESP_LOGW(TAG, "nvs_open(%s) -> %s", d->ns, esp_err_to_name(err));
	}
	*out = d->default_bool;
	return ESP_OK;
}

/* ------------------------------------------------------------------ */
/* Write                                                                */
/* ------------------------------------------------------------------ */

esp_err_t config_set_str(config_key_t key, const char *value)
{
	const config_descriptor_t *d = config_descriptor_for(key);
	if (!d || d->type != CFG_TYPE_STR || !value) {
		return ESP_ERR_INVALID_ARG;
	}
	if (strlen(value) + 1 > d->max_size) {
		return ESP_ERR_INVALID_SIZE;
	}
	nvs_handle_t h;
	esp_err_t err = nvs_open(d->ns, NVS_READWRITE, &h);
	if (err != ESP_OK) return err;
	err = nvs_set_str(h, d->nvs_key, value);
	if (err == ESP_OK) err = nvs_commit(h);
	nvs_close(h);
	return err;
}

esp_err_t config_set_bool(config_key_t key, bool value)
{
	const config_descriptor_t *d = config_descriptor_for(key);
	if (!d || d->type != CFG_TYPE_BOOL) return ESP_ERR_INVALID_ARG;
	nvs_handle_t h;
	esp_err_t err = nvs_open(d->ns, NVS_READWRITE, &h);
	if (err != ESP_OK) return err;
	err = nvs_set_u8(h, d->nvs_key, value ? 1u : 0u);
	if (err == ESP_OK) err = nvs_commit(h);
	nvs_close(h);
	return err;
}

esp_err_t config_get_u32(config_key_t key, uint32_t *out)
{
	const config_descriptor_t *d = config_descriptor_for(key);
	if (!d || d->type != CFG_TYPE_U32 || !out) return ESP_ERR_INVALID_ARG;
	nvs_handle_t h;
	esp_err_t err = nvs_open(d->ns, NVS_READONLY, &h);
	if (err == ESP_OK) {
		err = nvs_get_u32(h, d->nvs_key, out);
		nvs_close(h);
		if (err == ESP_OK) return ESP_OK;
		if (err != ESP_ERR_NVS_NOT_FOUND) return err;
	} else if (err != ESP_ERR_NVS_NOT_FOUND) {
		ESP_LOGW(TAG, "nvs_open(%s) -> %s", d->ns, esp_err_to_name(err));
	}
	*out = d->default_u32;
	return ESP_OK;
}

esp_err_t config_set_u32(config_key_t key, uint32_t value)
{
	const config_descriptor_t *d = config_descriptor_for(key);
	if (!d || d->type != CFG_TYPE_U32) return ESP_ERR_INVALID_ARG;
	nvs_handle_t h;
	esp_err_t err = nvs_open(d->ns, NVS_READWRITE, &h);
	if (err != ESP_OK) return err;
	err = nvs_set_u32(h, d->nvs_key, value);
	if (err == ESP_OK) err = nvs_commit(h);
	nvs_close(h);
	return err;
}

esp_err_t config_get_blob(config_key_t key, void *out, size_t out_size,
                          size_t *written)
{
	const config_descriptor_t *d = config_descriptor_for(key);
	if (!d || d->type != CFG_TYPE_BLOB || !out) return ESP_ERR_INVALID_ARG;
	nvs_handle_t h;
	esp_err_t err = nvs_open(d->ns, NVS_READONLY, &h);
	if (err != ESP_OK) return err;
	size_t sz = out_size;
	err = nvs_get_blob(h, d->nvs_key, out, &sz);
	nvs_close(h);
	if (err == ESP_OK && written) *written = sz;
	return err;
}

esp_err_t config_blob_size(config_key_t key, size_t *size)
{
	const config_descriptor_t *d = config_descriptor_for(key);
	if (!d || d->type != CFG_TYPE_BLOB || !size) return ESP_ERR_INVALID_ARG;
	nvs_handle_t h;
	esp_err_t err = nvs_open(d->ns, NVS_READONLY, &h);
	if (err != ESP_OK) {
		if (err == ESP_ERR_NVS_NOT_FOUND) {
			*size = 0;
			return ESP_OK;
		}
		return err;
	}
	*size = 0;
	err = nvs_get_blob(h, d->nvs_key, NULL, size);
	nvs_close(h);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		*size = 0;
		return ESP_OK;
	}
	return err;
}

esp_err_t config_set_blob(config_key_t key, const void *data, size_t len)
{
	const config_descriptor_t *d = config_descriptor_for(key);
	if (!d || d->type != CFG_TYPE_BLOB || (!data && len > 0)) {
		return ESP_ERR_INVALID_ARG;
	}
	if (len > d->max_size) return ESP_ERR_INVALID_SIZE;
	nvs_handle_t h;
	esp_err_t err = nvs_open(d->ns, NVS_READWRITE, &h);
	if (err != ESP_OK) return err;
	err = nvs_set_blob(h, d->nvs_key, data, len);
	if (err == ESP_OK) err = nvs_commit(h);
	nvs_close(h);
	return err;
}

esp_err_t config_erase(config_key_t key)
{
	const config_descriptor_t *d = config_descriptor_for(key);
	if (!d) return ESP_ERR_INVALID_ARG;
	nvs_handle_t h;
	esp_err_t err = nvs_open(d->ns, NVS_READWRITE, &h);
	if (err != ESP_OK) {
		return (err == ESP_ERR_NVS_NOT_FOUND) ? ESP_OK : err;
	}
	err = nvs_erase_key(h, d->nvs_key);
	if (err == ESP_OK) err = nvs_commit(h);
	if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
	nvs_close(h);
	return err;
}

esp_err_t config_set_committed(void)
{
	int rc = tyBusPublish(CONFIG_EVENT_COMMITTED, NULL, 0);
	return (rc == 0) ? ESP_OK : ESP_FAIL;
}

esp_err_t config_erase_all(void)
{
	/* Build a small set of distinct namespaces (descriptor count is
	 * tiny — linear scan beats hashmap). */
	const char *seen[CFG__COUNT] = {0};
	size_t n_seen = 0;
	for (size_t i = 0; i < CFG__COUNT; i++) {
		const char *ns = config_all_descriptors(NULL)[i].ns;
		bool dup = false;
		for (size_t j = 0; j < n_seen; j++) {
			if (seen[j] == ns) { dup = true; break; }
		}
		if (!dup) seen[n_seen++] = ns;
	}
	for (size_t j = 0; j < n_seen; j++) {
		nvs_handle_t h;
		esp_err_t err = nvs_open(seen[j], NVS_READWRITE, &h);
		if (err == ESP_OK) {
			nvs_erase_all(h);
			nvs_commit(h);
			nvs_close(h);
			ESP_LOGW(TAG, "erased namespace '%s'", seen[j]);
		} else if (err != ESP_ERR_NVS_NOT_FOUND) {
			ESP_LOGW(TAG, "nvs_open(%s) for erase -> %s",
			         seen[j], esp_err_to_name(err));
		}
	}
	return ESP_OK;
}

/* ------------------------------------------------------------------ */
/* Diagnostics                                                          */
/* ------------------------------------------------------------------ */

void config_dump(void)
{
	ESP_LOGI(TAG, "current config:");
	for (size_t i = 0; i < CFG__COUNT; i++) {
		const config_descriptor_t *d = &config_all_descriptors(NULL)[i];
		switch (d->type) {
		case CFG_TYPE_STR: {
			char buf[160];
			(void)config_get_str(d->key, buf, sizeof(buf), NULL);
			if (d->secret) {
				ESP_LOGI(TAG, "  %-16s = %s",
				         d->name, buf[0] ? "***" : "(unset)");
			} else {
				ESP_LOGI(TAG, "  %-16s = \"%s\"", d->name, buf);
			}
			break;
		}
		case CFG_TYPE_BOOL: {
			bool v = false;
			(void)config_get_bool(d->key, &v);
			ESP_LOGI(TAG, "  %-16s = %s", d->name, v ? "true" : "false");
			break;
		}
		case CFG_TYPE_U32: {
			uint32_t v = 0;
			(void)config_get_u32(d->key, &v);
			ESP_LOGI(TAG, "  %-16s = %u", d->name, (unsigned)v);
			break;
		}
		case CFG_TYPE_BLOB: {
			size_t sz = 0;
			(void)config_blob_size(d->key, &sz);
			if (d->secret) {
				ESP_LOGI(TAG, "  %-16s = %s (%u bytes)",
				         d->name, sz ? "***" : "(unset)",
				         (unsigned)sz);
			} else {
				ESP_LOGI(TAG, "  %-16s = (%u bytes)",
				         d->name, (unsigned)sz);
			}
			break;
		}
		}
	}
}

esp_err_t config_init(void)
{
	/* NVS is initialised by net_stack_init() in app.c before us. The
	 * registry itself is stateless — the descriptor table is const
	 * and lookups go straight to NVS. We just print the resolved
	 * values so first-boot logs show what defaults were picked. */
	config_dump();
	return ESP_OK;
}
