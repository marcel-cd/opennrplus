// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   enrol_store.c
 * @brief  The cloud's answer into the gateway's identity.
 *
 * DER -> PEM happens here: the identity layer stores certificates as
 * PEM, which the mbedtls / esp-mqtt consumers take. The cloud sends DER
 * on the wire because that halves the answer.
 *
 * The network (Network ID, keys, the gateway's Long RD ID, the MAC
 * configuration) is not in the answer: the cloud's retained
 * NetworkConfig on tb/<gw>/network brings it (net_config, plan 2.4).
 *
 * A gateway that belongs to a cloud (its pin, identity.h) takes a
 * certificate only from that one: enrol_pin.c.
 */
#include "enrol.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "identity.h"
#include "mbedtls/error.h"
#include "mbedtls/md.h"
#include "mbedtls/pem.h"

static const char *TAG = "cloud.enrol";

/* One certificate as PEM: 28 B header + 4/3 of the DER in base64 with
 * its line breaks + 26 B footer — 1.1 KB for the largest leaf the
 * answer carries (768 B DER). The chain: what the identity stores at
 * most (config_table.c). */
#define CERT_PEM_MAX  1280
#define CHAIN_PEM_MAX 4096

static void sha256_to_hex(const uint8_t *data, size_t len, char out_hex[65])
{
	static const char hex[] = "0123456789abcdef";
	uint8_t hash[32] = {0};
	const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);

	if (info == NULL || mbedtls_md(info, data, len, hash) != 0) {
		ESP_LOGE(TAG, "sha256 failed");
	}
	for (int i = 0; i < 32; i++) {
		out_hex[i * 2]     = hex[hash[i] >> 4];
		out_hex[i * 2 + 1] = hex[hash[i] & 0x0f];
	}
	out_hex[64] = '\0';
}

/* DER -> PEM ("-----BEGIN CERTIFICATE-----…\n"). Appends a trailing NUL
 * but returns the byte count WITHOUT it so the caller can stack PEMs
 * back-to-back when building a chain blob. */
static int der_to_pem_cert(const uint8_t *der, size_t der_len,
                           char *out, size_t out_size, size_t *out_len)
{
	size_t olen = 0;
	int rc = mbedtls_pem_write_buffer("-----BEGIN CERTIFICATE-----\n",
	                                  "-----END CERTIFICATE-----\n", der, der_len,
	                                  (unsigned char *)out, out_size, &olen);

	if (rc != 0) {
		char err[80];

		mbedtls_strerror(rc, err, sizeof(err));
		ESP_LOGE(TAG, "pem_write_buffer: -0x%04x %s", (unsigned)-rc, err);
		return -1;
	}
	/* mbedtls_pem_write_buffer counts the trailing NUL. */
	*out_len = olen > 0 ? olen - 1 : 0;
	return 0;
}

/* The certificate as PEM into the identity — and its chain, unless one
 * is stored: that one is the gateway's pin and stays. */
static esp_err_t store_pem(const onrp_cloud_EnrolResponse *resp, const char *fp_hex,
                           bool with_chain, char *cert_pem, char *chain_pem)
{
	size_t cert_len = 0;
	size_t chain_len = 0;
	char valid_until[32] = {0};

	if (der_to_pem_cert(resp->cert_der.bytes, resp->cert_der.size, cert_pem, CERT_PEM_MAX,
	                    &cert_len) != 0) {
		return ESP_ERR_INVALID_RESPONSE;
	}
	for (pb_size_t i = 0; with_chain && i < resp->chain_certs_der_count; i++) {
		size_t n = 0;

		if (der_to_pem_cert(resp->chain_certs_der[i].bytes, resp->chain_certs_der[i].size,
		                    chain_pem + chain_len, CHAIN_PEM_MAX - chain_len, &n) != 0) {
			ESP_LOGE(TAG, "chain[%u] DER->PEM failed", (unsigned)i);
			return ESP_ERR_INVALID_RESPONSE;
		}
		chain_len += n;
	}
	/* The validity as UTC ISO-8601: for the shell only, nothing in the
	 * gateway parses it back. */
	if (resp->valid_until_unix > 0) {
		time_t t = (time_t)resp->valid_until_unix;
		struct tm tm;

		gmtime_r(&t, &tm);
		strftime(valid_until, sizeof(valid_until), "%Y-%m-%dT%H:%M:%SZ", &tm);
	}
	return identity_persist_cloud_bundle(cert_pem, cert_len + 1, chain_pem,
	                                     chain_len > 0 ? chain_len + 1 : 0,
	                                     resp->broker_host, (uint16_t)resp->broker_port,
	                                     valid_until, fp_hex);
}

/* Whether the answer's certificate is the one on file. */
static bool is_stored(const char *fp_hex)
{
	char have[65] = {0};

	return identity_is_enrolled() &&
	       identity_get_cert_fingerprint(have, sizeof(have)) == ESP_OK &&
	       strcmp(have, fp_hex) == 0;
}

enrol_result_t enrol_store(const char *gateway_code, const onrp_cloud_EnrolResponse *resp)
{
	char fp_hex[65];

	if (gateway_code == NULL || gateway_code[0] == '\0' || resp->cert_der.size == 0 ||
	    resp->broker_host[0] == '\0' || resp->broker_port == 0 ||
	    resp->broker_port > UINT16_MAX) {
		ESP_LOGE(TAG, "the cloud's answer misses %s",
		         gateway_code == NULL || gateway_code[0] == '\0' ? "the gateway's code"
		         : resp->cert_der.size == 0 ? "the certificate" : "the broker");
		return ENROL_FAILED;
	}
	/* The certificate's fingerprint as the cloud knows it: SHA-256
	 * over its DER (mqtt_cfg.c sends it with every PUBLISH). */
	sha256_to_hex(resp->cert_der.bytes, resp->cert_der.size, fp_hex);
	if (is_stored(fp_hex)) {
		return ENROL_UNCHANGED;
	}

	bool had = identity_is_enrolled();
	bool pinned = identity_has_pin();

	if (pinned && !enrol_pin_allows(resp)) {
		return ENROL_NOT_OURS; /* logged */
	}

	/* 5 KB for the moment of storing: from the heap, not static. */
	char *pem = malloc(CERT_PEM_MAX + CHAIN_PEM_MAX);

	if (pem == NULL) {
		ESP_LOGE(TAG, "no memory to store the cloud's answer");
		return ENROL_FAILED;
	}

	/* The code first: the certificate makes the gateway "added", and
	 * whoever then asks for the code finds it. */
	esp_err_t err = identity_set_code(gateway_code);

	if (err == ESP_OK) {
		err = store_pem(resp, fp_hex, !pinned, pem, pem + CERT_PEM_MAX);
	}
	free(pem);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "storing the cloud's answer: %s", esp_err_to_name(err));
		if (!had) {
			/* Not half of it: the gateway asks again. Its pin, if it
			 * had one, is not this answer's to take away. */
			identity_forget_cloud(pinned);
		}
		/* A new certificate for an added gateway: what is on file
		 * stays, and its fingerprint is not this answer's — the next
		 * check stores the answer again. */
		return ENROL_FAILED;
	}
	return ENROL_STORED;
}
