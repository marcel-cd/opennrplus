// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   config.h
 * @brief  Typed config registry over NVS.
 *
 * Single source of truth for all persisted gateway settings. Each key
 * is declared once in config.c with type, NVS namespace/key, max size,
 * compile-time default (sourced from menuconfig), and a `secret` flag
 * that hides it from diagnostic dumps.
 *
 * Read APIs first try NVS; on ESP_ERR_NVS_NOT_FOUND they return the
 * Kconfig-supplied default — so first-boot with empty NVS behaves
 * exactly as before. Write APIs commit to NVS immediately. After a
 * batch of writes, callers invoke config_set_committed() to publish
 * CONFIG_EVENT_COMMITTED on the tybus, and dependent modules
 * (wifi.c, mqtt.c, …) re-read the keys they care about and restart
 * their backends if relevant.
 */
#ifndef CONFIG_CONFIG_H
#define CONFIG_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config_keys.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	CFG_TYPE_STR,
	CFG_TYPE_BOOL,
	CFG_TYPE_U32,
	CFG_TYPE_BLOB,
} config_type_t;

typedef struct {
	config_key_t  key;
	const char   *name;        /* human-readable label, used in dumps */
	config_type_t type;
	const char   *ns;          /* NVS namespace (≤15 chars) */
	const char   *nvs_key;     /* NVS key (≤15 chars) */
	bool          secret;      /* dump masks the value with "***" */
	size_t        max_size;    /* STR: buffer size incl. NUL; BLOB: max bytes */
	const char   *default_str; /* used by CFG_TYPE_STR if NVS empty */
	bool          default_bool;/* used by CFG_TYPE_BOOL if NVS empty */
	uint32_t      default_u32; /* used by CFG_TYPE_U32 if NVS empty */
} config_descriptor_t;

esp_err_t config_init(void);

/* ---- Read ---------------------------------------------------------- */
/* Fall back to compile-time default on ESP_ERR_NVS_NOT_FOUND. */
esp_err_t config_get_str(config_key_t key, char *out, size_t out_size,
                         size_t *written);
esp_err_t config_get_bool(config_key_t key, bool *out);
esp_err_t config_get_u32 (config_key_t key, uint32_t *out);
/* Blob read: copies up to out_size bytes; *written gets the actual
 * stored size. ESP_ERR_NVS_NOT_FOUND if absent. No default-fallback. */
esp_err_t config_get_blob(config_key_t key, void *out, size_t out_size,
                          size_t *written);
/* Convenience: returns the stored size without copying. */
esp_err_t config_blob_size(config_key_t key, size_t *size);

/* ---- Write --------------------------------------------------------- */
/* Commit to NVS immediately. Caller is expected to follow a batch of
 * writes with config_set_committed() to notify subscribers. */
esp_err_t config_set_str (config_key_t key, const char *value);
esp_err_t config_set_bool(config_key_t key, bool value);
esp_err_t config_set_u32 (config_key_t key, uint32_t value);
esp_err_t config_set_blob(config_key_t key, const void *data, size_t len);

/* Erase a single key (used to wipe one-shot tokens after consumption). */
esp_err_t config_erase(config_key_t key);

/* Publish CONFIG_EVENT_COMMITTED on the tybus. */
esp_err_t config_set_committed(void);

/* Erase every NVS namespace referenced by the descriptor table. Used
 * for factory reset. */
esp_err_t config_erase_all(void);

/* Log every setting at INFO. Secrets show as "***". */
void config_dump(void);

/* Lookup metadata for a key, or NULL if invalid. */
const config_descriptor_t *config_descriptor_for(config_key_t key);

/* Iterate all descriptors. Sets *count and returns the array base. */
const config_descriptor_t *config_all_descriptors(size_t *count);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* CONFIG_CONFIG_H */
