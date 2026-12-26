// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   identity.c
 */
#include "identity.h"

#include <string.h>

#include "config/config.h"
#include "esp_log.h"

static const char *TAG = "identity";

esp_err_t identity_get_code(char *out, size_t out_size)
{
	return config_get_str(CFG_GW_CODE, out, out_size, NULL);
}

esp_err_t identity_get_cert_pem(void *out, size_t out_size, size_t *written)
{
	return config_get_blob(CFG_CLOUD_CERT_PEM, out, out_size, written);
}

esp_err_t identity_get_chain_pem(void *out, size_t out_size, size_t *written)
{
	return config_get_blob(CFG_CLOUD_CHAIN_PEM, out, out_size, written);
}

esp_err_t identity_get_cert_fingerprint(char *out, size_t out_size)
{
	return config_get_str(CFG_CLOUD_CERT_FINGERPRINT, out, out_size, NULL);
}

esp_err_t identity_get_broker_host(char *out, size_t out_size)
{
	return config_get_str(CFG_CLOUD_BROKER_HOST, out, out_size, NULL);
}

esp_err_t identity_get_broker_port(uint16_t *out)
{
	if (!out) return ESP_ERR_INVALID_ARG;
	uint32_t v = 0;
	esp_err_t err = config_get_u32(CFG_CLOUD_BROKER_PORT, &v);
	if (err != ESP_OK) return err;
	if (v > UINT16_MAX) return ESP_ERR_INVALID_SIZE;
	*out = (uint16_t)v;
	return ESP_OK;
}

esp_err_t identity_get_cloud_url(char *out, size_t out_size)
{
	return config_get_str(CFG_CLOUD_URL, out, out_size, NULL);
}

bool identity_cloud_url_given(void)
{
	uint32_t v = 0;

	return config_get_u32(CFG_CLOUD_URL_GIVEN, &v) == ESP_OK && v != 0;
}

esp_err_t identity_set_cloud_url(const char *url, bool given)
{
	if (!url || !*url) {
		return ESP_ERR_INVALID_ARG;
	}
	if (identity_cloud_url_given() != given) {
		esp_err_t err = config_set_u32(CFG_CLOUD_URL_GIVEN, given ? 1 : 0);

		if (err != ESP_OK) return err;
	}
	return config_set_str(CFG_CLOUD_URL, url);
}

esp_err_t identity_set_broker(const char *host, uint16_t port)
{
	if (!host || !*host || port == 0) {
		return ESP_ERR_INVALID_ARG;
	}
	esp_err_t err = config_set_str(CFG_CLOUD_BROKER_HOST, host);

	return err == ESP_OK ? config_set_u32(CFG_CLOUD_BROKER_PORT, port) : err;
}

bool identity_has_pin(void)
{
	size_t sz = 0;

	return config_blob_size(CFG_CLOUD_CHAIN_PEM, &sz) == ESP_OK && sz > 0;
}

bool identity_is_enrolled(void)
{
	size_t sz = 0;
	char code[17] = {0};

	if (config_blob_size(CFG_CLOUD_CERT_PEM, &sz) != ESP_OK || sz == 0) {
		return false;
	}
	/* A certificate without a code is not one of a cloud that named
	 * this gateway: it says hello and gets both. */
	return identity_get_code(code, sizeof(code)) == ESP_OK && code[0] != '\0';
}

esp_err_t identity_set_code(const char *code)
{
	if (!code || !*code) {
		return ESP_ERR_INVALID_ARG;
	}
	return config_set_str(CFG_GW_CODE, code);
}

esp_err_t identity_persist_cloud_bundle(
	const char *cert_pem,    size_t cert_len,
	const char *chain_pem,   size_t chain_len,
	const char *broker_host, uint16_t broker_port,
	const char *valid_until,
	const char *fingerprint)
{
	if (!cert_pem || cert_len == 0 || !broker_host || !fingerprint) {
		return ESP_ERR_INVALID_ARG;
	}
	esp_err_t err;

	if (chain_pem && chain_len > 0) {
		err = config_set_blob(CFG_CLOUD_CHAIN_PEM, chain_pem, chain_len);
		if (err != ESP_OK) return err;
	}

	err = config_set_blob(CFG_CLOUD_CERT_PEM, cert_pem, cert_len);
	if (err != ESP_OK) return err;

	err = identity_set_broker(broker_host, broker_port);
	if (err != ESP_OK) return err;

	if (valid_until && *valid_until) {
		err = config_set_str(CFG_CLOUD_CERT_VALID_UNTIL, valid_until);
		if (err != ESP_OK) return err;
	}

	/* The fingerprint last: on file, it says the whole bundle is (a
	 * check compares it with the cloud's answer, enrol_store.c). */
	err = config_set_str(CFG_CLOUD_CERT_FINGERPRINT, fingerprint);
	if (err != ESP_OK) return err;

	ESP_LOGI(TAG, "cloud bundle persisted (broker=%s:%u, fp=%.16s…)",
	         broker_host, broker_port, fingerprint);
	return ESP_OK;
}

void identity_forget_cloud(bool keep_pin)
{
	(void)config_erase(CFG_CLOUD_CERT_PEM);
	(void)config_erase(CFG_CLOUD_BROKER_HOST);
	(void)config_erase(CFG_CLOUD_BROKER_PORT);
	(void)config_erase(CFG_CLOUD_CERT_FINGERPRINT);
	(void)config_erase(CFG_CLOUD_CERT_VALID_UNTIL);
	(void)config_erase(CFG_GW_CODE);
	if (!keep_pin) {
		(void)config_erase(CFG_CLOUD_CHAIN_PEM);
		(void)config_erase(CFG_CLOUD_URL);
		(void)config_erase(CFG_CLOUD_URL_GIVEN);
	}
}
