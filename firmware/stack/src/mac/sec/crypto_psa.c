// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Crypto backend on the PSA Crypto API: AES-128 CMAC and CTR for MAC
 * security mode 1 (TS 103 636-4 cl. 5.9.1). Keys are volatile PSA keys,
 * one per purpose ("two keys, one for integrity protection and another
 * for encryption", cl. 5.9.1.1).
 */

#include <errno.h>
#include <string.h>

#include <psa/crypto.h>

#include <onrp/mac/sec.h>

#include "crypto.h"

static int import(const uint8_t key[16], psa_key_usage_t usage, psa_algorithm_t alg,
		  uint32_t *id)
{
	psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
	psa_key_id_t kid;
	psa_status_t st;

	psa_set_key_type(&a, PSA_KEY_TYPE_AES);
	psa_set_key_bits(&a, 128);
	psa_set_key_lifetime(&a, PSA_KEY_LIFETIME_VOLATILE);
	psa_set_key_usage_flags(&a, usage);
	psa_set_key_algorithm(&a, alg);
	st = psa_import_key(&a, key, ONRP_SEC_KEY_LEN, &kid);
	psa_reset_key_attributes(&a);
	if (st != PSA_SUCCESS) {
		return -EIO;
	}
	*id = (uint32_t)kid;
	return 0;
}

int onrp_sec_keys_import(struct onrp_sec_keys *k, const uint8_t integrity_key[16],
			  const uint8_t cipher_key[16])
{
	int err;

	if (k == NULL || integrity_key == NULL || cipher_key == NULL) {
		return -EINVAL;
	}
	if (psa_crypto_init() != PSA_SUCCESS) {
		return -EIO;
	}
	err = import(integrity_key, PSA_KEY_USAGE_SIGN_MESSAGE | PSA_KEY_USAGE_VERIFY_MESSAGE,
		     PSA_ALG_CMAC, &k->integrity);
	if (err) {
		return err;
	}
	/* CTR deciphers by enciphering: the encrypt usage is enough. */
	err = import(cipher_key, PSA_KEY_USAGE_ENCRYPT, PSA_ALG_CTR, &k->cipher);
	if (err) {
		(void)psa_destroy_key((psa_key_id_t)k->integrity);
		k->integrity = 0;
	}
	return err;
}

void onrp_sec_keys_destroy(struct onrp_sec_keys *k)
{
	if (k == NULL) {
		return;
	}
	(void)psa_destroy_key((psa_key_id_t)k->integrity);
	(void)psa_destroy_key((psa_key_id_t)k->cipher);
	k->integrity = 0;
	k->cipher = 0;
}

int onrp_sec_crypto_cmac(uint32_t key, const uint8_t *data, size_t len, uint8_t mac[16])
{
	size_t n = 0;
	psa_status_t st = psa_mac_compute((psa_key_id_t)key, PSA_ALG_CMAC, data, len,
					  mac, 16, &n);

	return (st == PSA_SUCCESS && n == 16) ? 0 : -EIO;
}

int onrp_sec_crypto_ctr(uint32_t key, const uint8_t iv[16], uint8_t *data, size_t len)
{
	psa_cipher_operation_t op = PSA_CIPHER_OPERATION_INIT;
	/* Bounce buffer: in-place operation is not guaranteed by every PSA
	 * implementation. Output never runs ahead of the input consumed. */
	uint8_t tmp[64];
	size_t in = 0, out = 0, n;
	psa_status_t st;

	st = psa_cipher_encrypt_setup(&op, (psa_key_id_t)key, PSA_ALG_CTR);
	if (st == PSA_SUCCESS) {
		st = psa_cipher_set_iv(&op, iv, 16);
	}
	while (st == PSA_SUCCESS && in < len) {
		size_t chunk = len - in < 48 ? len - in : 48;

		st = psa_cipher_update(&op, data + in, chunk, tmp, sizeof(tmp), &n);
		in += chunk;
		if (st == PSA_SUCCESS && out + n <= in) {
			memcpy(data + out, tmp, n);
			out += n;
		}
	}
	if (st == PSA_SUCCESS) {
		st = psa_cipher_finish(&op, tmp, sizeof(tmp), &n);
		if (st == PSA_SUCCESS && out + n <= len) {
			memcpy(data + out, tmp, n);
			out += n;
		}
	}
	if (st != PSA_SUCCESS) {
		(void)psa_cipher_abort(&op);
	}
	memset(tmp, 0, sizeof(tmp));
	return (st == PSA_SUCCESS && out == len) ? 0 : -EIO;
}
