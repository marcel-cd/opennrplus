// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Each joined node's OSCORE context of its join and the Key Index of the
 * newest MAC pair it holds (plan 5.5, doc/architecture.org K2): NVS
 * namespace "joinosc", key "o<Long RD ID in hex>", the context as this
 * firmware lays it out (only the host reads it back). Written before
 * every message that uses it (the sender's sequence number, RFC 8613
 * B.1). The keys in it never reach the log.
 */

#include <stdio.h>
#include <string.h>

#include "nvs.h"

#include "join_priv.h"

#define NS      "joinosc"
#define REC_VER 1U

typedef struct __attribute__((packed)) {
	uint8_t ver;
	uint8_t key_index;
	uint8_t osc[sizeof(struct onrp_oscore)];
} rec_t;

static nvs_handle_t s_nvs;
static bool s_open;

static void key_of(uint32_t long_rd_id, char key[8])
{
	(void)snprintf(key, 8, "o%04x", (unsigned int)(long_rd_id & 0xFFFFU));
}

esp_err_t join_osc_init(void)
{
	esp_err_t err = nvs_open(NS, NVS_READWRITE, &s_nvs);

	s_open = err == ESP_OK;
	return err;
}

esp_err_t join_osc_put(uint32_t long_rd_id, const struct onrp_oscore *o, uint8_t key_index)
{
	static rec_t r; /* the join task's */
	char key[8];
	esp_err_t err;

	if (!s_open) {
		return ESP_ERR_INVALID_STATE;
	}
	r.ver = REC_VER;
	r.key_index = key_index;
	memcpy(r.osc, o, sizeof(r.osc));
	key_of(long_rd_id, key);
	err = nvs_set_blob(s_nvs, key, &r, sizeof(r));
	memset(&r, 0, sizeof(r));
	return err == ESP_OK ? nvs_commit(s_nvs) : err;
}

esp_err_t join_osc_take(uint32_t long_rd_id, struct onrp_oscore *o, uint8_t *key_index)
{
	static rec_t r;
	size_t len = sizeof(r);
	char key[8];
	esp_err_t err;

	if (!s_open) {
		return ESP_ERR_INVALID_STATE;
	}
	key_of(long_rd_id, key);
	err = nvs_get_blob(s_nvs, key, &r, &len);
	if (err == ESP_OK && (len != sizeof(r) || r.ver != REC_VER)) {
		err = ESP_ERR_INVALID_VERSION;
	}
	if (err == ESP_OK) {
		if (o != NULL) {
			memcpy(o, r.osc, sizeof(*o));
		}
		*key_index = r.key_index;
	}
	memset(&r, 0, sizeof(r));
	return err;
}

uint8_t join_osc_index(uint32_t long_rd_id)
{
	uint8_t k = JOIN_OSC_NO_INDEX;

	return join_osc_take(long_rd_id, NULL, &k) == ESP_OK ? k : JOIN_OSC_NO_INDEX;
}

void join_osc_remove(uint32_t long_rd_id)
{
	char key[8];

	if (s_open) {
		key_of(long_rd_id, key);
		if (nvs_erase_key(s_nvs, key) == ESP_OK) {
			(void)nvs_commit(s_nvs);
		}
	}
}
