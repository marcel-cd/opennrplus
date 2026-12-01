// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * crypto.h on the PSA crypto API (PSA Certified Crypto API 1.x): TF-M on
 * the node, mbedTLS 4 / TF-PSA-Crypto on the gateway host, mbedTLS on
 * native_sim for the tests. Every key is imported as a volatile key for
 * one operation and destroyed after it.
 */

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include <psa/crypto.h>

#include <onrp/join/crypto.h>

#define P256_PUB_LEN (1U + 2U * ONRP_JOIN_P256_LEN) /* 0x04 || x || y */
#define AEAD_ALG     PSA_ALG_AEAD_WITH_SHORTENED_TAG(PSA_ALG_CCM, ONRP_JOIN_AEAD_TAG)

int onrp_join_crypto_init(void)
{
	return psa_crypto_init() == PSA_SUCCESS ? 0 : -EIO;
}

int onrp_join_sha256(const struct onrp_join_part *parts, size_t n,
		     uint8_t out[ONRP_JOIN_HASH_LEN])
{
	psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
	psa_status_t st = psa_hash_setup(&op, PSA_ALG_SHA_256);
	size_t len;

	for (size_t i = 0; st == PSA_SUCCESS && i < n; i++) {
		st = psa_hash_update(&op, parts[i].p, parts[i].len);
	}
	if (st == PSA_SUCCESS) {
		st = psa_hash_finish(&op, out, ONRP_JOIN_HASH_LEN, &len);
	}
	if (st != PSA_SUCCESS) {
		(void)psa_hash_abort(&op);
		return -EIO;
	}
	return 0;
}

static psa_status_t import(psa_key_type_t type, size_t bits, psa_key_usage_t usage,
			   psa_algorithm_t alg, const uint8_t *key, size_t len, psa_key_id_t *id)
{
	psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;

	psa_set_key_type(&a, type);
	psa_set_key_bits(&a, bits);
	psa_set_key_usage_flags(&a, usage);
	psa_set_key_algorithm(&a, alg);
	return psa_import_key(&a, key, len, id);
}

int onrp_join_hmac_sha256(const uint8_t *key, size_t key_len, const struct onrp_join_part *parts,
			  size_t n, uint8_t out[ONRP_JOIN_HASH_LEN])
{
	/* An empty key (HKDF without a salt, RFC 5869 2.2) is HMAC's
	 * zero padding anyway: the same as 32 zero octets. */
	static const uint8_t zeros[ONRP_JOIN_HASH_LEN];
	const psa_algorithm_t alg = PSA_ALG_HMAC(PSA_ALG_SHA_256);
	psa_mac_operation_t op = PSA_MAC_OPERATION_INIT;
	psa_key_id_t id = PSA_KEY_ID_NULL;
	size_t len;

	if (key_len == 0U) {
		key = zeros;
		key_len = sizeof(zeros);
	}

	psa_status_t st = import(PSA_KEY_TYPE_HMAC, PSA_BYTES_TO_BITS(key_len),
				 PSA_KEY_USAGE_SIGN_MESSAGE, alg, key, key_len, &id);

	if (st == PSA_SUCCESS) {
		st = psa_mac_sign_setup(&op, id, alg);
	}
	for (size_t i = 0; st == PSA_SUCCESS && i < n; i++) {
		st = psa_mac_update(&op, parts[i].p, parts[i].len);
	}
	if (st == PSA_SUCCESS) {
		st = psa_mac_sign_finish(&op, out, ONRP_JOIN_HASH_LEN, &len);
	}
	if (st != PSA_SUCCESS) {
		(void)psa_mac_abort(&op);
	}
	(void)psa_destroy_key(id);
	return st == PSA_SUCCESS ? 0 : -EIO;
}

int onrp_join_hkdf_expand(const uint8_t prk[ONRP_JOIN_HASH_LEN], const uint8_t *info,
			  size_t info_len, uint8_t *out, size_t out_len)
{
	uint8_t t[ONRP_JOIN_HASH_LEN];
	size_t t_len = 0;

	if (out_len > 255U * ONRP_JOIN_HASH_LEN) {
		return -EINVAL;
	}
	for (uint8_t i = 1; out_len > 0U; i++) {
		const struct onrp_join_part parts[] = {{t, t_len}, {info, info_len}, {&i, 1}};
		size_t n = out_len < sizeof(t) ? out_len : sizeof(t);
		int err = onrp_join_hmac_sha256(prk, ONRP_JOIN_HASH_LEN, parts, 3, t);

		if (err) {
			return err;
		}
		memcpy(out, t, n);
		out += n;
		out_len -= n;
		t_len = sizeof(t);
	}
	memset(t, 0, sizeof(t));
	return 0;
}

static psa_status_t import_p256(const uint8_t sk[ONRP_JOIN_P256_LEN], psa_key_id_t *id)
{
	return import(PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1), 256, PSA_KEY_USAGE_DERIVE,
		      PSA_ALG_ECDH, sk, ONRP_JOIN_P256_LEN, id);
}

static psa_status_t export_xy(psa_key_id_t id, uint8_t x[ONRP_JOIN_P256_LEN],
			      uint8_t y[ONRP_JOIN_P256_LEN])
{
	uint8_t pub[P256_PUB_LEN];
	size_t len;
	psa_status_t st = psa_export_public_key(id, pub, sizeof(pub), &len);

	if (st == PSA_SUCCESS && (len != sizeof(pub) || pub[0] != 0x04U)) {
		st = PSA_ERROR_GENERIC_ERROR;
	}
	if (st == PSA_SUCCESS) {
		memcpy(x, &pub[1], ONRP_JOIN_P256_LEN);
		memcpy(y, &pub[1 + ONRP_JOIN_P256_LEN], ONRP_JOIN_P256_LEN);
	}
	return st;
}

int onrp_join_p256_keygen(uint8_t sk[ONRP_JOIN_P256_LEN], uint8_t x[ONRP_JOIN_P256_LEN],
			  uint8_t y[ONRP_JOIN_P256_LEN])
{
	psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
	psa_key_id_t id = PSA_KEY_ID_NULL;
	size_t len;

	psa_set_key_type(&a, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
	psa_set_key_bits(&a, 256);
	psa_set_key_usage_flags(&a, PSA_KEY_USAGE_EXPORT | PSA_KEY_USAGE_DERIVE);
	psa_set_key_algorithm(&a, PSA_ALG_ECDH);

	psa_status_t st = psa_generate_key(&a, &id);

	if (st == PSA_SUCCESS) {
		st = psa_export_key(id, sk, ONRP_JOIN_P256_LEN, &len);
	}
	if (st == PSA_SUCCESS) {
		st = export_xy(id, x, y);
	}
	(void)psa_destroy_key(id);
	return st == PSA_SUCCESS ? 0 : -EIO;
}

int onrp_join_p256_public(const uint8_t sk[ONRP_JOIN_P256_LEN], uint8_t x[ONRP_JOIN_P256_LEN],
			  uint8_t y[ONRP_JOIN_P256_LEN])
{
	psa_key_id_t id = PSA_KEY_ID_NULL;
	psa_status_t st = import_p256(sk, &id);

	if (st == PSA_SUCCESS) {
		st = export_xy(id, x, y); /* the public part is always exportable */
	}
	(void)psa_destroy_key(id);
	return st == PSA_SUCCESS ? 0 : -EINVAL;
}

int onrp_join_p256_ecdh(const uint8_t sk[ONRP_JOIN_P256_LEN], const uint8_t x[ONRP_JOIN_P256_LEN],
			const uint8_t *y, uint8_t out[ONRP_JOIN_P256_LEN])
{
	uint8_t peer[P256_PUB_LEN] = {0x04U};
	psa_key_id_t id = PSA_KEY_ID_NULL;
	size_t len;

	memcpy(&peer[1], x, ONRP_JOIN_P256_LEN);
	if (y != NULL) {
		memcpy(&peer[1 + ONRP_JOIN_P256_LEN], y, ONRP_JOIN_P256_LEN);
	} else if (onrp_join_p256_y(x, &peer[1 + ONRP_JOIN_P256_LEN]) != 0) {
		return -EINVAL;
	}

	psa_status_t st = import_p256(sk, &id);

	if (st == PSA_SUCCESS) {
		st = psa_raw_key_agreement(PSA_ALG_ECDH, id, peer, sizeof(peer), out,
					   ONRP_JOIN_P256_LEN, &len);
	}
	(void)psa_destroy_key(id);
	if (st == PSA_ERROR_INVALID_ARGUMENT) {
		return -EINVAL;
	}
	return (st == PSA_SUCCESS && len == ONRP_JOIN_P256_LEN) ? 0 : -EIO;
}

static int aead(bool enc, const uint8_t key[ONRP_JOIN_AEAD_KEY],
		const uint8_t nonce[ONRP_JOIN_AEAD_NONCE], const uint8_t *aad, size_t aad_len,
		const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap)
{
	psa_key_id_t id = PSA_KEY_ID_NULL;
	size_t len;
	psa_status_t st = import(PSA_KEY_TYPE_AES, 128,
				 enc ? PSA_KEY_USAGE_ENCRYPT : PSA_KEY_USAGE_DECRYPT, AEAD_ALG, key,
				 ONRP_JOIN_AEAD_KEY, &id);

	if (st == PSA_SUCCESS) {
		st = enc ? psa_aead_encrypt(id, AEAD_ALG, nonce, ONRP_JOIN_AEAD_NONCE, aad,
					    aad_len, in, in_len, out, out_cap, &len)
			 : psa_aead_decrypt(id, AEAD_ALG, nonce, ONRP_JOIN_AEAD_NONCE, aad,
					    aad_len, in, in_len, out, out_cap, &len);
	}
	(void)psa_destroy_key(id);
	if (st == PSA_ERROR_INVALID_SIGNATURE) {
		return -EBADMSG;
	}
	return (st == PSA_SUCCESS && len == out_cap) ? 0 : -EIO;
}

int onrp_join_aead_encrypt(const uint8_t key[ONRP_JOIN_AEAD_KEY],
			   const uint8_t nonce[ONRP_JOIN_AEAD_NONCE], const uint8_t *aad,
			   size_t aad_len, const uint8_t *pt, size_t pt_len, uint8_t *out)
{
	return aead(true, key, nonce, aad, aad_len, pt, pt_len, out, pt_len + ONRP_JOIN_AEAD_TAG);
}

int onrp_join_aead_decrypt(const uint8_t key[ONRP_JOIN_AEAD_KEY],
			   const uint8_t nonce[ONRP_JOIN_AEAD_NONCE], const uint8_t *aad,
			   size_t aad_len, const uint8_t *in, size_t in_len, uint8_t *out)
{
	if (in_len < ONRP_JOIN_AEAD_TAG) {
		return -EBADMSG;
	}
	return aead(false, key, nonce, aad, aad_len, in, in_len, out, in_len - ONRP_JOIN_AEAD_TAG);
}

int onrp_join_random(uint8_t *out, size_t len)
{
	return psa_generate_random(out, len) == PSA_SUCCESS ? 0 : -EIO;
}
