// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * crypto.h on nrf_oberon (nrfxlib), in the application image: the
 * node's backend (CONFIG_ONRP_JOIN_CRYPTO_OBERON). TF-M's minimal
 * profile offers random numbers and hashing only, and its flash and RAM
 * blocks are fixed by the Thingy:91 X layout, so key agreement, HMAC
 * and AES-CCM run here, in software, as the MAC's AES does (decided
 * 2026-12-01, doc/join/library.org). Random numbers still come from TF-M
 * (the CryptoCell's DRBG) through psa_generate_random().
 *
 * Long operations (a P-256 multiplication: tens of ms) belong in the
 * join thread, never in the PHY event thread or the MAC's work queue.
 */

#include <errno.h>
#include <string.h>

#include <psa/crypto.h>

#include <ocrypto_aes_ccm.h>
#include <ocrypto_ecdh_p256.h>
#include <ocrypto_hmac_sha256.h>
#include <ocrypto_sha256.h>

#include <onrp/join/crypto.h>

#define KEYGEN_TRIES 8 /* a random 32-octet value is a valid key but with ~2^-32 */

int onrp_join_crypto_init(void)
{
	return psa_crypto_init() == PSA_SUCCESS ? 0 : -EIO;
}

int onrp_join_sha256(const struct onrp_join_part *parts, size_t n,
		     uint8_t out[ONRP_JOIN_HASH_LEN])
{
	ocrypto_sha256_ctx ctx;

	ocrypto_sha256_init(&ctx);
	for (size_t i = 0; i < n; i++) {
		ocrypto_sha256_update(&ctx, parts[i].p, parts[i].len);
	}
	ocrypto_sha256_final(&ctx, out);
	return 0;
}

int onrp_join_hmac_sha256(const uint8_t *key, size_t key_len, const struct onrp_join_part *parts,
			  size_t n, uint8_t out[ONRP_JOIN_HASH_LEN])
{
	static const uint8_t zeros[ONRP_JOIN_HASH_LEN]; /* no salt (RFC 5869 2.2) */
	ocrypto_hmac_sha256_ctx ctx;

	if (key_len == 0U) {
		key = zeros;
		key_len = sizeof(zeros);
	}
	ocrypto_hmac_sha256_init(&ctx, key, key_len);
	for (size_t i = 0; i < n; i++) {
		ocrypto_hmac_sha256_update(&ctx, parts[i].p, parts[i].len);
	}
	ocrypto_hmac_sha256_final(&ctx, out);
	memset(&ctx, 0, sizeof(ctx));
	return 0;
}

int onrp_join_p256_public(const uint8_t sk[ONRP_JOIN_P256_LEN], uint8_t x[ONRP_JOIN_P256_LEN],
			  uint8_t y[ONRP_JOIN_P256_LEN])
{
	uint8_t pk[2 * ONRP_JOIN_P256_LEN];

	if (ocrypto_ecdh_p256_public_key(pk, sk) != 0) {
		return -EINVAL;
	}
	memcpy(x, pk, ONRP_JOIN_P256_LEN);
	memcpy(y, &pk[ONRP_JOIN_P256_LEN], ONRP_JOIN_P256_LEN);
	return 0;
}

int onrp_join_p256_keygen(uint8_t sk[ONRP_JOIN_P256_LEN], uint8_t x[ONRP_JOIN_P256_LEN],
			  uint8_t y[ONRP_JOIN_P256_LEN])
{
	for (int i = 0; i < KEYGEN_TRIES; i++) {
		int err = onrp_join_random(sk, ONRP_JOIN_P256_LEN);

		if (err) {
			return err;
		}
		if (onrp_join_p256_public(sk, x, y) == 0) {
			return 0; /* 0 < sk < n */
		}
	}
	memset(sk, 0, ONRP_JOIN_P256_LEN);
	return -EIO;
}

int onrp_join_p256_ecdh(const uint8_t sk[ONRP_JOIN_P256_LEN], const uint8_t x[ONRP_JOIN_P256_LEN],
			const uint8_t *y, uint8_t out[ONRP_JOIN_P256_LEN])
{
	uint8_t pk[2 * ONRP_JOIN_P256_LEN];

	memcpy(pk, x, ONRP_JOIN_P256_LEN);
	if (y != NULL) {
		memcpy(&pk[ONRP_JOIN_P256_LEN], y, ONRP_JOIN_P256_LEN);
	} else if (onrp_join_p256_y(x, &pk[ONRP_JOIN_P256_LEN]) != 0) {
		return -EINVAL;
	}
	/* -1: a point not on the curve or a bad private key */
	return ocrypto_ecdh_p256_common_secret(out, sk, pk) == 0 ? 0 : -EINVAL;
}

int onrp_join_aead_encrypt(const uint8_t key[ONRP_JOIN_AEAD_KEY],
			   const uint8_t nonce[ONRP_JOIN_AEAD_NONCE], const uint8_t *aad,
			   size_t aad_len, const uint8_t *pt, size_t pt_len, uint8_t *out)
{
	ocrypto_aes_ccm_encrypt(out, &out[pt_len], ONRP_JOIN_AEAD_TAG, pt, pt_len, key,
				ONRP_JOIN_AEAD_KEY, nonce, ONRP_JOIN_AEAD_NONCE, aad, aad_len);
	return 0;
}

int onrp_join_aead_decrypt(const uint8_t key[ONRP_JOIN_AEAD_KEY],
			   const uint8_t nonce[ONRP_JOIN_AEAD_NONCE], const uint8_t *aad,
			   size_t aad_len, const uint8_t *in, size_t in_len, uint8_t *out)
{
	if (in_len < ONRP_JOIN_AEAD_TAG) {
		return -EBADMSG;
	}

	size_t ct_len = in_len - ONRP_JOIN_AEAD_TAG;

	if (ocrypto_aes_ccm_decrypt(out, &in[ct_len], ONRP_JOIN_AEAD_TAG, in, ct_len, key,
				    ONRP_JOIN_AEAD_KEY, nonce, ONRP_JOIN_AEAD_NONCE, aad,
				    aad_len) != 0) {
		memset(out, 0, ct_len);
		return -EBADMSG;
	}
	return 0;
}

int onrp_join_random(uint8_t *out, size_t len)
{
	return psa_generate_random(out, len) == PSA_SUCCESS ? 0 : -EIO;
}
