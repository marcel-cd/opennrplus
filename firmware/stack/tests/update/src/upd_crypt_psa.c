// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * upd_crypt.h on PSA (mbedTLS on native_sim): the PC test's backend. The
 * node runs upd_crypt_oberon.c; both follow the same port, so the test
 * runs the unpacker as the node does with another AES and SHA-256.
 */

#include <errno.h>
#include <string.h>

#include <psa/crypto.h>

#include "upd_crypt.h"

static psa_aead_operation_t op;
static psa_key_id_t kid;
static psa_hash_operation_t hop;

static int key_in(const uint8_t key[UPD_KEY_LEN])
{
	psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;

	if (psa_crypto_init() != PSA_SUCCESS) {
		return -EIO;
	}
	psa_set_key_type(&a, PSA_KEY_TYPE_AES);
	psa_set_key_bits(&a, 128);
	psa_set_key_usage_flags(&a, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
	psa_set_key_algorithm(&a, PSA_ALG_GCM);
	return psa_import_key(&a, key, UPD_KEY_LEN, &kid) == PSA_SUCCESS ? 0 : -EIO;
}

static void key_out(void)
{
	(void)psa_destroy_key(kid);
	kid = 0;
}

int upd_gcm_start(const uint8_t key[UPD_KEY_LEN], const uint8_t nonce[UPD_NONCE_LEN],
		  const uint8_t *aad, size_t aad_len)
{
	int err = key_in(key);

	if (err != 0) {
		return err;
	}
	op = psa_aead_operation_init();
	if (psa_aead_decrypt_setup(&op, kid, PSA_ALG_GCM) != PSA_SUCCESS ||
	    psa_aead_set_nonce(&op, nonce, UPD_NONCE_LEN) != PSA_SUCCESS ||
	    psa_aead_update_ad(&op, aad, aad_len) != PSA_SUCCESS) {
		upd_gcm_abort();
		return -EIO;
	}
	return 0;
}

int upd_gcm_dec(const uint8_t *in, uint8_t *out, size_t len)
{
	uint8_t buf[512];
	size_t n = 0;

	if (len > sizeof(buf) - 16U ||
	    psa_aead_update(&op, in, len, buf, sizeof(buf), &n) != PSA_SUCCESS || n != len) {
		return -EIO;
	}
	memcpy(out, buf, n);
	return 0;
}

int upd_gcm_check(const uint8_t tag[UPD_TAG_LEN])
{
	uint8_t rest[16];
	size_t n = 0;
	psa_status_t s = psa_aead_verify(&op, rest, sizeof(rest), &n, tag, UPD_TAG_LEN);

	(void)psa_aead_abort(&op);
	key_out();
	return s == PSA_SUCCESS && n == 0U ? 0 : -EACCES;
}

void upd_gcm_abort(void)
{
	(void)psa_aead_abort(&op);
	key_out();
}

int upd_gcm_tag_empty(const uint8_t key[UPD_KEY_LEN], const uint8_t nonce[UPD_NONCE_LEN],
		      const uint8_t *aad, size_t aad_len, uint8_t tag[UPD_TAG_LEN])
{
	size_t n = 0;
	int err = key_in(key);

	if (err == 0 && (psa_aead_encrypt(kid, PSA_ALG_GCM, nonce, UPD_NONCE_LEN, aad, aad_len,
					  NULL, 0, tag, UPD_TAG_LEN, &n) != PSA_SUCCESS ||
			 n != UPD_TAG_LEN)) {
		err = -EIO;
	}
	key_out();
	return err;
}

void upd_sha_start(void)
{
	hop = psa_hash_operation_init();
	(void)psa_crypto_init();
	(void)psa_hash_setup(&hop, PSA_ALG_SHA_256);
}

void upd_sha_add(const uint8_t *data, size_t len)
{
	(void)psa_hash_update(&hop, data, len);
}

void upd_sha_end(uint8_t out[UPD_HASH_LEN])
{
	size_t n = 0;

	if (psa_hash_finish(&hop, out, UPD_HASH_LEN, &n) != PSA_SUCCESS) {
		memset(out, 0, UPD_HASH_LEN);
	}
}
