// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   keystore_fp.c
 * @brief  The gateway's fingerprint: what an operator compares before
 *         adding this gateway to a cloud (rule G1).
 *
 * SHA-256 over the DER of the public key's SubjectPublicKeyInfo, the
 * first 8 octets as 16 hex digits, upper case, in four groups:
 * `3F9A-2C71-88B0-E4D2`. The cloud computes the same from the key in
 * the certificate request (cloud/hello.c). All 32 octets: what the
 * cloud's proof of a replaced board names (keystore_key_hash()).
 */
#include "keystore.h"
#include "keystore_priv.h"

#include <string.h>

#include "esp_log.h"
#include "mbedtls/pk.h"
#include "psa/crypto.h"

static const char *TAG = "keystore";

/* The SubjectPublicKeyInfo of an EC P-256 key is 91 octets. */
#define SPKI_MAX 128

static char s_fp[KEYSTORE_FP_LEN];

/* The DER of a public key's SubjectPublicKeyInfo, written at the END of
 * der (mbedtls); its length, 0: none. */
static size_t spki_of(const mbedtls_pk_context *pk, uint8_t der[SPKI_MAX])
{
	int n = mbedtls_pk_write_pubkey_der(pk, der, SPKI_MAX);

	return n > 0 ? (size_t)n : 0U;
}

/* The same of the gateway's own key. */
static size_t own_spki(uint8_t der[SPKI_MAX])
{
	mbedtls_pk_context pk;
	size_t n = 0;

	mbedtls_pk_init(&pk);
	if (keystore_load_pk(&pk) == 0) {
		n = spki_of(&pk, der);
	}
	mbedtls_pk_free(&pk);
	return n;
}

bool keystore_key_hash(uint8_t out[KEYSTORE_KEY_HASH_LEN])
{
	uint8_t der[SPKI_MAX];
	size_t hash_len = 0;
	size_t n = own_spki(der);

	return n != 0U && psa_crypto_init() == PSA_SUCCESS &&
	       psa_hash_compute(PSA_ALG_SHA_256, der + sizeof(der) - n, n, out,
				KEYSTORE_KEY_HASH_LEN, &hash_len) == PSA_SUCCESS &&
	       hash_len == KEYSTORE_KEY_HASH_LEN;
}

esp_err_t keystore_fp_compute(void)
{
	static const char hex[] = "0123456789ABCDEF";
	uint8_t hash[KEYSTORE_KEY_HASH_LEN];

	if (!keystore_key_hash(hash)) {
		ESP_LOGE(TAG, "no fingerprint of the public key");
		s_fp[0] = '\0';
		return ESP_FAIL;
	}

	char *p = s_fp;

	for (int i = 0; i < 8; i++) {
		if (i > 0 && i % 2 == 0) {
			*p++ = '-';
		}
		*p++ = hex[hash[i] >> 4];
		*p++ = hex[hash[i] & 0x0f];
	}
	*p = '\0';
	return ESP_OK;
}

bool keystore_is_own_key(const struct mbedtls_pk_context *pub)
{
	uint8_t own[SPKI_MAX];
	uint8_t theirs[SPKI_MAX];
	size_t n = own_spki(own);

	/* Both through the same writer: the same key gives the same octets. */
	return pub != NULL && n != 0U && spki_of(pub, theirs) == n &&
	       memcmp(own + sizeof(own) - n, theirs + sizeof(theirs) - n, n) == 0;
}

const char *keystore_fingerprint(void)
{
	return s_fp;
}
