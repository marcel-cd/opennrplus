// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The network's join key pair (doc/architecture.md J3, K1): what a
 * pledge pins at its first join. Made here at the first start and kept
 * in NVS (namespace "join", key "sk"); a gateway of a cloud gets the
 * network's from the cloud instead, so all its gateways show the same
 * one (plan 3.4). The private key is never logged.
 */

#include <string.h>

#include "esp_log.h"
#include "nvs.h"

#include <onrp/join/crypto.h>
#include <onrp/join/edhoc.h>

#include "join_priv.h"

static const char *TAG = "join_key";

#define NS      "join"
#define KEY_SK  "sk"
#define SUBJECT "jrc"
#define KID     0x01U

esp_err_t join_key_load(join_key_t *k)
{
	nvs_handle_t h;
	size_t len = sizeof(k->sk);
	uint8_t fp[ONRP_EDHOC_FINGERPRINT_LEN];
	bool made = false;
	esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
	int rc;

	if (err != ESP_OK) {
		return err;
	}
	memset(k, 0, sizeof(*k));
	err = nvs_get_blob(h, KEY_SK, k->sk, &len);
	if (err == ESP_OK && len == sizeof(k->sk)) {
		rc = onrp_join_p256_public(k->sk, k->x, k->y);
	} else {
		rc = onrp_join_p256_keygen(k->sk, k->x, k->y);
		if (rc == 0) {
			err = nvs_set_blob(h, KEY_SK, k->sk, sizeof(k->sk));
			err = err == ESP_OK ? nvs_commit(h) : err;
			made = true;
		}
	}
	nvs_close(h);
	if (rc != 0 || err != ESP_OK) {
		memset(k, 0, sizeof(*k));
		ESP_LOGE(TAG, "no join key (%d, %s)", rc, esp_err_to_name(err));
		return err != ESP_OK ? err : ESP_FAIL;
	}
	k->kid = KID;
	rc = onrp_edhoc_ccs_build(SUBJECT, &k->kid, 1, k->x, k->y, k->cred, sizeof(k->cred));
	if (rc <= 0 || onrp_edhoc_fingerprint(k->x, k->y, fp) != 0) {
		memset(k, 0, sizeof(*k));
		return ESP_FAIL;
	}
	k->cred_len = (size_t)rc;
	for (size_t i = 0; i < sizeof(fp); i++) {
		static const char hex[] = "0123456789abcdef";

		k->fp[2 * i] = hex[fp[i] >> 4];
		k->fp[2 * i + 1] = hex[fp[i] & 0x0F];
	}
	ESP_LOGI(TAG, "%s: the network's join key %s", made ? "created" : "loaded", k->fp);
	return ESP_OK;
}
