// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   keystore.c
 * @brief  EC P-256 software keystore (mbedtls + flash-encrypted NVS).
 *
 * Per gateway-firmware-contract §1, §10 and our CRA default-class
 * self-assessment (EN 18031-1), the production keystore is this same
 * soft mbedtls implementation paired with platform hardening:
 *   - Flash encryption (AES-XTS, eFuse FLASH_ENCRYPTION key).
 *   - Secure Boot V2 (signed bootloader + app image).
 *   - NVS encryption (per-entry wrapped blobs).
 *   - JTAG / debug surfaces eFuse-disabled at manufacturing.
 * The bytes leave NVS only after the eFuse-decrypted flash read — an
 * attacker without the eFuse key cannot recover the PEM. Compile-time
 * guards plus sdkconfig.defaults.release ensure all four are armed in
 * release builds.
 *
 * The PSA key is generated with EXPORT permitted because mbedtls /
 * esp-mqtt's mTLS path needs the PEM bytes available at sign time.
 * Higher CRA classes (Annex III/IV) or a stricter threat model should
 * land a keystore_ds.c using the ESP32-S3 Digital Signature peripheral
 * — not required for default-class certification.
 *
 * mbedtls 4.x in IDF 6.0 made the legacy `mbedtls_pk_setup` / `ecp.h`
 * surface private; the public path is PSA crypto, with
 * `mbedtls_pk_copy_from_psa()` bridging back to the pk_context that
 * x509write_csr expects.
 */
#include "keystore.h"
#include "keystore_priv.h"

#include "config/config.h"
#include "config/config_keys.h"
#include "esp_log.h"
#include "sdkconfig.h"

#include "mbedtls/error.h"
#include "mbedtls/pk.h"
#include "mbedtls/x509_csr.h"
#include "psa/crypto.h"

#include <string.h>

/* Sanity gate: this file is the implementation behind KEYSTORE_SOFT.
 * If a future build adds keystore_ds.c (or similar) the choice will
 * become a `choice` block and only one impl will compile in. */
#if !defined(CONFIG_ONRP_KEYSTORE_SOFT)
#  error "keystore.c is the soft impl; CONFIG_ONRP_KEYSTORE_SOFT must be set"
#endif

/* Release builds require the platform hardening that justifies storing
 * the key as a PEM blob (see contract §1, §10). Catch a misconfigured
 * release build at compile time rather than at audit time. */
#if defined(CONFIG_ONRP_GW_RELEASE)
#  if !defined(CONFIG_SECURE_FLASH_ENC_ENABLED)
#    error "release + soft keystore needs CONFIG_SECURE_FLASH_ENC_ENABLED — see sdkconfig.defaults.release"
#  endif
#  if !defined(CONFIG_SECURE_BOOT_V2_ENABLED)
#    error "release + soft keystore needs CONFIG_SECURE_BOOT_V2_ENABLED — see sdkconfig.defaults.release"
#  endif
#  if !defined(CONFIG_NVS_ENCRYPTION)
#    error "release + soft keystore needs CONFIG_NVS_ENCRYPTION — see sdkconfig.defaults.release"
#  endif
#endif

static const char *TAG = "keystore";

#define KEY_PEM_MAX  512   /* EC P-256 PEM is ~230 bytes; pad for safety */

static void log_mbedtls_err(const char *step, int rc)
{
	char buf[80];
	mbedtls_strerror(rc, buf, sizeof(buf));
	ESP_LOGE(TAG, "%s: -0x%04x %s", step, (unsigned)-rc, buf);
}

/* ---- Keypair generation via PSA ----------------------------------- */

static esp_err_t generate_keypair_pem(char *out, size_t out_size)
{
	psa_status_t        st = psa_crypto_init();
	if (st != PSA_SUCCESS) {
		ESP_LOGE(TAG, "psa_crypto_init -> %d", (int)st);
		return ESP_FAIL;
	}

	psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
	psa_set_key_usage_flags(&attr,
		PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_EXPORT);
	psa_set_key_algorithm(&attr, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
	psa_set_key_type(&attr,
		PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
	psa_set_key_bits(&attr, 256);

	psa_key_id_t key_id = 0;
	st = psa_generate_key(&attr, &key_id);
	if (st != PSA_SUCCESS) {
		ESP_LOGE(TAG, "psa_generate_key -> %d", (int)st);
		return ESP_FAIL;
	}

	/* Bridge the volatile PSA key into a pk_context so we can export
	 * it as PEM. The PSA key gets destroyed at the end — we'll store
	 * the PEM in NVS and re-parse it on each subsequent boot/CSR. */
	mbedtls_pk_context pk;
	mbedtls_pk_init(&pk);
	int rc = mbedtls_pk_copy_from_psa(key_id, &pk);
	if (rc != 0) { log_mbedtls_err("pk_copy_from_psa", rc); goto cleanup; }

	rc = mbedtls_pk_write_key_pem(&pk,
	                              (unsigned char *)out, out_size);
	if (rc != 0) { log_mbedtls_err("pk_write_key_pem", rc); goto cleanup; }

cleanup:
	mbedtls_pk_free(&pk);
	psa_destroy_key(key_id);
	return rc == 0 ? ESP_OK : ESP_FAIL;
}

static esp_err_t ensure_keypair(void)
{
	size_t sz = 0;
	if (config_blob_size(CFG_CLOUD_PRIV_KEY_PEM, &sz) == ESP_OK && sz > 0) {
		ESP_LOGI(TAG, "keypair present (%u bytes)", (unsigned)sz);
		return ESP_OK;
	}

	ESP_LOGW(TAG, "no keypair on file — generating fresh EC P-256 (one-time)");
	char pem[KEY_PEM_MAX] = {0};
	esp_err_t err = generate_keypair_pem(pem, sizeof(pem));
	if (err != ESP_OK) {
		return err;
	}

	/* Persist with the trailing NUL so blob reads round-trip cleanly
	 * through libc string APIs. */
	size_t pem_len = strlen(pem) + 1;
	err = config_set_blob(CFG_CLOUD_PRIV_KEY_PEM, pem, pem_len);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "config_set_blob -> %s", esp_err_to_name(err));
	}
	memset(pem, 0, sizeof(pem));
	return err;
}

/* ---- Public API --------------------------------------------------- */

esp_err_t keystore_init(void)
{
#if defined(CONFIG_ONRP_GW_RELEASE)
	ESP_LOGI(TAG, "EC P-256 soft keystore (release — PEM in NVS, "
	              "protected by flash-enc + Secure Boot V2 + NVS-enc)");
#else
	ESP_LOGI(TAG, "EC P-256 soft keystore (dev — PEM in NVS, "
	              "no platform hardening; not for production)");
#endif
	esp_err_t err = ensure_keypair();

	return err == ESP_OK ? keystore_fp_compute() : err;
}

int keystore_load_pk(mbedtls_pk_context *pk)
{
	char pem[KEY_PEM_MAX] = {0};
	size_t pem_len = 0;
	esp_err_t err = config_get_blob(CFG_CLOUD_PRIV_KEY_PEM,
	                                pem, sizeof(pem), &pem_len);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "no keypair on disk: %s", esp_err_to_name(err));
		return -1;
	}
	int rc = mbedtls_pk_parse_key(pk,
	                              (const unsigned char *)pem, pem_len,
	                              NULL, 0);
	memset(pem, 0, sizeof(pem));
	if (rc != 0) { log_mbedtls_err("pk_parse_key", rc); }
	return rc;
}

/* Set up a CSR writer with the on-disk keypair + Subject CN=<cn>.
 * Caller owns lifetime: must mbedtls_x509write_csr_free + mbedtls_pk_free
 * regardless of return. Returns 0 on success, mbedtls negative or -1 on
 * failure (already logged). */
static int csr_prepare(const char *cn,
                       mbedtls_x509write_csr *csr,
                       mbedtls_pk_context *pk)
{
	int rc = keystore_load_pk(pk);

	if (rc != 0) { return rc; }

	char subject[64];
	int n = snprintf(subject, sizeof(subject), "CN=%s", cn);
	if (n < 0 || n >= (int)sizeof(subject)) {
		ESP_LOGE(TAG, "subject name overflow");
		return -1;
	}
	rc = mbedtls_x509write_csr_set_subject_name(csr, subject);
	if (rc != 0) { log_mbedtls_err("set_subject_name", rc); return rc; }

	mbedtls_x509write_csr_set_md_alg(csr, MBEDTLS_MD_SHA256);
	mbedtls_x509write_csr_set_key(csr, pk);

	/* No SAN: the cloud takes the public key and the proof of its
	 * possession from the request and names the gateway itself. */
	return 0;
}

esp_err_t keystore_build_csr_pem(const char *cn,
                                 char *out, size_t out_size,
                                 size_t *written)
{
	if (!cn || !*cn || !out || out_size == 0) {
		return ESP_ERR_INVALID_ARG;
	}

	mbedtls_x509write_csr csr;
	mbedtls_pk_context    pk;
	int rc;

	mbedtls_x509write_csr_init(&csr);
	mbedtls_pk_init(&pk);

	rc = csr_prepare(cn, &csr, &pk);
	if (rc != 0) goto cleanup;

	rc = mbedtls_x509write_csr_pem(&csr,
	                               (unsigned char *)out, out_size);
	if (rc != 0) { log_mbedtls_err("csr_pem", rc); goto cleanup; }

	if (written) *written = strlen(out);

cleanup:
	mbedtls_x509write_csr_free(&csr);
	mbedtls_pk_free(&pk);
	return rc == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t keystore_build_csr_der(const char *cn,
                                 uint8_t *out, size_t out_size,
                                 size_t *written)
{
	if (!cn || !*cn || !out || out_size == 0 || !written) {
		return ESP_ERR_INVALID_ARG;
	}

	mbedtls_x509write_csr csr;
	mbedtls_pk_context    pk;
	int rc;

	mbedtls_x509write_csr_init(&csr);
	mbedtls_pk_init(&pk);

	rc = csr_prepare(cn, &csr, &pk);
	if (rc != 0) goto cleanup;

	/* mbedtls_x509write_csr_der writes from the END of the buffer
	 * (return value is the length); shift to the front for caller
	 * convenience so they can hand `out, *written` straight to a
	 * pb_bytes_array_t or a wire-encoder. */
	rc = mbedtls_x509write_csr_der(&csr, out, out_size);
	if (rc < 0) { log_mbedtls_err("csr_der", rc); goto cleanup; }

	size_t n = (size_t)rc;
	memmove(out, out + out_size - n, n);
	*written = n;
	rc = 0;

cleanup:
	mbedtls_x509write_csr_free(&csr);
	mbedtls_pk_free(&pk);
	return rc == 0 ? ESP_OK : ESP_FAIL;
}
