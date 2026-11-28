// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   config.c
 * @brief  Typed config registry implementation.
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

/* Per-feature namespaces. Default is "cfg" for legacy keys; cloud-
 * assigned material lives in "cloud" so a `factory reset preserve
 * pairing` could wipe it independently of user prefs (future-proofing
 * — today config_erase_all() iterates every distinct namespace). */
#define NS_DEFAULT "cfg"
#define NS_FACTORY "factory"
#define NS_CLOUD   "cloud"
#define NS_FLEET   "fleet"
#define NS_RADIO   "radio"

/* Designated-initialiser table; `[CFG_KEY] = { ... }` keeps the
 * descriptor array in sync with the enum even as keys are reordered. */
static const config_descriptor_t kDescriptors[CFG__COUNT] = {
	[CFG_GW_CODE] = {
		.key = CFG_GW_CODE,
		.name = "gw.code",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "gw_code",
		.max_size = 16 + 1,
		.default_str = CONFIG_ONRP_GW_CODE,
	},
	[CFG_GW_REGION] = {
		.key = CFG_GW_REGION,
		.name = "gw.region",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "gw_region",
		.max_size = 32 + 1,
		.default_str = CONFIG_ONRP_GW_REGION,
	},
	[CFG_WIFI_SSID] = {
		.key = CFG_WIFI_SSID,
		.name = "wifi.ssid",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "wifi_ssid",
		.max_size = 32 + 1,
		.default_str = CONFIG_ONRP_GW_WIFI_SSID,
	},
	[CFG_WIFI_PASSWORD] = {
		.key = CFG_WIFI_PASSWORD,
		.name = "wifi.password",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "wifi_psk",
		.secret = true,
		.max_size = 64 + 1,
		.default_str = CONFIG_ONRP_GW_WIFI_PASSWORD,
	},
	[CFG_MQTT_URI] = {
		.key = CFG_MQTT_URI,
		.name = "mqtt.uri",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "mqtt_uri",
		.max_size = 128 + 1,
		.default_str = CONFIG_ONRP_GW_MQTT_URI,
	},
	[CFG_MQTT_USERNAME] = {
		.key = CFG_MQTT_USERNAME,
		.name = "mqtt.username",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "mqtt_user",
		.max_size = 64 + 1,
		.default_str = CONFIG_ONRP_GW_MQTT_USERNAME,
	},
	[CFG_MQTT_PASSWORD] = {
		.key = CFG_MQTT_PASSWORD,
		.name = "mqtt.password",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "mqtt_pass",
		.secret = true,
		.max_size = 64 + 1,
		.default_str = CONFIG_ONRP_GW_MQTT_PASSWORD,
	},
	[CFG_COMMISSIONED] = {
		.key = CFG_COMMISSIONED,
		.name = "commissioned",
		.type = CFG_TYPE_BOOL,
		.ns = NS_DEFAULT,
		.nvs_key = "commissioned",
		.default_bool = false,
	},

	/* ---- Identity (operator-supplied via BLE EnrolRequest) ---- */
	[CFG_FACTORY_SERIAL] = {
		.key = CFG_FACTORY_SERIAL,
		.name = "factory.serial",
		.type = CFG_TYPE_STR,
		.ns = NS_FACTORY,
		.nvs_key = "serial",
		.max_size = 12 + 1,
	},
	[CFG_FACTORY_CLAIM_TOKEN] = {
		.key = CFG_FACTORY_CLAIM_TOKEN,
		.name = "factory.claim_token",
		.type = CFG_TYPE_STR,
		.ns = NS_FACTORY,
		.nvs_key = "claim_token",
		.secret = true,
		.max_size = 16 + 1,
	},

	/* ---- Cloud-assigned (from /gateways/enrol response) ---- */
	[CFG_CLOUD_CERT_PEM] = {
		.key = CFG_CLOUD_CERT_PEM,
		.name = "cloud.cert_pem",
		.type = CFG_TYPE_BLOB,
		.ns = NS_CLOUD,
		.nvs_key = "cert_pem",
		.max_size = 4096,
	},
	[CFG_CLOUD_CHAIN_PEM] = {
		.key = CFG_CLOUD_CHAIN_PEM,
		.name = "cloud.chain_pem",
		.type = CFG_TYPE_BLOB,
		.ns = NS_CLOUD,
		.nvs_key = "chain_pem",
		.max_size = 4096,
	},
	[CFG_CLOUD_PRIV_KEY_PEM] = {
		.key = CFG_CLOUD_PRIV_KEY_PEM,
		.name = "cloud.priv_key_pem",
		.type = CFG_TYPE_BLOB,
		.ns = NS_CLOUD,
		.nvs_key = "priv_key_pem",
		.secret = true,
		.max_size = 512,
	},
	[CFG_CLOUD_BROKER_HOST] = {
		.key = CFG_CLOUD_BROKER_HOST,
		.name = "cloud.broker_host",
		.type = CFG_TYPE_STR,
		.ns = NS_CLOUD,
		.nvs_key = "broker_host",
		.max_size = 64 + 1,
	},
	[CFG_CLOUD_BROKER_PORT] = {
		.key = CFG_CLOUD_BROKER_PORT,
		.name = "cloud.broker_port",
		.type = CFG_TYPE_U32,
		.ns = NS_CLOUD,
		.nvs_key = "broker_port",
		.default_u32 = 8883,
	},
	[CFG_CLOUD_CERT_FINGERPRINT] = {
		.key = CFG_CLOUD_CERT_FINGERPRINT,
		.name = "cloud.cert_fp",
		.type = CFG_TYPE_STR,
		.ns = NS_CLOUD,
		.nvs_key = "cert_fp",
		.max_size = 64 + 1,
	},
	[CFG_CLOUD_CERT_VALID_UNTIL] = {
		.key = CFG_CLOUD_CERT_VALID_UNTIL,
		.name = "cloud.cert_until",
		.type = CFG_TYPE_STR,
		.ns = NS_CLOUD,
		.nvs_key = "cert_until",
		.max_size = 32,
	},

	/* ---- Mesh fleet identity (cloud-assigned, post-enrol) ---- */
	[CFG_FLEET_ID] = {
		.key = CFG_FLEET_ID,
		.name = "fleet.id",
		.type = CFG_TYPE_U32,
		.ns = NS_FLEET,
		.nvs_key = "id",
		.default_u32 = 0,
	},
	[CFG_FLEET_PAN] = {
		.key = CFG_FLEET_PAN,
		.name = "fleet.pan",
		.type = CFG_TYPE_U32,
		.ns = NS_FLEET,
		.nvs_key = "pan",
		.default_u32 = 0,  /* 0 = unset; fleet.c maps to discovery PAN */
	},
	[CFG_FLEET_K1_KEY] = {
		.key = CFG_FLEET_K1_KEY,
		.name = "fleet.k1_key",
		.type = CFG_TYPE_BLOB,
		.ns = NS_FLEET,
		.nvs_key = "k1_key",
		.secret = true,
		.max_size = 16,
	},
	[CFG_FLEET_K2_KEY] = {
		.key = CFG_FLEET_K2_KEY,
		.name = "fleet.k2_key",
		.type = CFG_TYPE_BLOB,
		.ns = NS_FLEET,
		.nvs_key = "k2_key",
		.secret = true,
		.max_size = 16,
	},
	[CFG_FLEET_SHORT_ADDR] = {
		.key = CFG_FLEET_SHORT_ADDR,
		.name = "fleet.short_addr",
		.type = CFG_TYPE_U32,
		.ns = NS_FLEET,
		.nvs_key = "short_addr",
		.default_u32 = 0,  /* 0 = none allocated; the EFR keeps TSCH down */
	},
	[CFG_DEVICE_ROSTER] = {
		.key = CFG_DEVICE_ROSTER,
		.name = "fleet.device_roster",
		.type = CFG_TYPE_BLOB,
		.ns = NS_FLEET,
		.nvs_key = "dev_roster",
		.secret = false,
		/* Header (20 B) + 500 entries × 11 B (EUI-64, hw_model,
		 * short address) = 5520 B — see device_roster.c. The cap
		 * stays at its older, larger value. */
		.max_size = 11500,
	},
	[CFG_MESH_OTA_MANIFEST] = {
		.key = CFG_MESH_OTA_MANIFEST,
		.name = "mesh_ota.manifest",
		.type = CFG_TYPE_BLOB,
		.ns = NS_FLEET,
		.nvs_key = "mesh_ota_man",
		/* Header (8 B) + 4 slots × ~690 B = ~2770 B with the verify
		 * metadata (url 257 B + signature 64 B per slot) needed to
		 * re-emit OnrpMeshOtaNotify on reboot recovery. Sized with
		 * headroom. The struct is mesh_ota_manifest_t in
		 * modules/mesh_ota_store/mesh_ota_store.h. */
		.max_size = 3200,
	},
	[CFG_RADIO_NET] = {
		.key = CFG_RADIO_NET,
		.name = "radio.net",
		.type = CFG_TYPE_BLOB,
		.ns = NS_RADIO,
		.nvs_key = "net",
		.secret = true,   /* carries the MAC keys */
		.max_size = 42,
	},
};

const config_descriptor_t *config_descriptor_for(config_key_t key)
{
	if ((unsigned)key >= CFG__COUNT) return NULL;
	return &kDescriptors[key];
}

const config_descriptor_t *config_all_descriptors(size_t *count)
{
	if (count) *count = CFG__COUNT;
	return kDescriptors;
}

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
		const char *ns = kDescriptors[i].ns;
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
		const config_descriptor_t *d = &kDescriptors[i];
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
