// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The network's join key pair (doc/architecture.org J3, K1): what a
 * pledge pins at its first join. The network's, in its join part
 * (net_config_join.c): the gateway's own when it made the network, so a
 * follower and a board that took the network over show the same one.
 * The gateway's own is made at the first start and kept in NVS (namespace
 * "join", key "sk"); it is used too when the network has none. The
 * private key is never logged.
 */

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "nvs.h"

#include <onrp/join/crypto.h>
#include <onrp/join/edhoc.h>

#include "join_priv.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "join_key";

#define NS      "join"
#define KEY_SK  "sk"
#define SUBJECT "jrc"
#define KID     0x01U

/* The gateway's own key: loaded, or made at the first start. */
static esp_err_t own(join_key_t *k, bool *made)
{
	nvs_handle_t h;
	size_t len = sizeof(k->sk);
	esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
	int rc;

	if (err != ESP_OK) {
		return err;
	}
	err = nvs_get_blob(h, KEY_SK, k->sk, &len);
	if (err == ESP_OK && len == sizeof(k->sk)) {
		rc = onrp_join_p256_public(k->sk, k->x, k->y);
	} else {
		rc = onrp_join_p256_keygen(k->sk, k->x, k->y);
		if (rc == 0) {
			err = nvs_set_blob(h, KEY_SK, k->sk, sizeof(k->sk));
			err = err == ESP_OK ? nvs_commit(h) : err;
			*made = true;
		}
	}
	nvs_close(h);
	return rc != 0 ? ESP_FAIL : err;
}

esp_err_t join_server_own_key(uint8_t sk[32])
{
	join_key_t *k = calloc(1, sizeof(*k)); /* the credential's room: not on a stack */
	bool made = false;
	esp_err_t err = k != NULL ? own(k, &made) : ESP_ERR_NO_MEM;

	if (err == ESP_OK) {
		memcpy(sk, k->sk, sizeof(k->sk));
	}
	if (k != NULL) {
		memset(k, 0, sizeof(*k));
		free(k);
	}
	return err;
}

esp_err_t join_key_load(join_key_t *k)
{
	uint8_t fp[ONRP_EDHOC_FINGERPRINT_LEN];
	net_config_join_t net;
	bool made = false;
	const char *from = "its own";
	esp_err_t err = ESP_OK;
	int rc;

	memset(k, 0, sizeof(*k));
	if (net_config_join_get(&net) && net.has_key) {
		memcpy(k->sk, net.key, sizeof(k->sk));
		err = onrp_join_p256_public(k->sk, k->x, k->y) == 0 ? ESP_OK : ESP_ERR_INVALID_ARG;
		from = "the network's";
	} else {
		err = own(k, &made);
	}
	memset(&net, 0, sizeof(net));
	if (err != ESP_OK) {
		memset(k, 0, sizeof(*k));
		ESP_LOGE(TAG, "no join key (%s)", esp_err_to_name(err));
		return err;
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
	ESP_LOGI(TAG, "%s: the network's join key %s (%s)", made ? "created" : "loaded", k->fp,
		 from);
	return ESP_OK;
}
