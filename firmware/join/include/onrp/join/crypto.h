// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The crypto EDHOC cipher suite 2 and OSCORE need (RFC 9528 3.6,
 * RFC 8613 3.2): SHA-256, HMAC-SHA-256 / HKDF, ECDH on P-256,
 * AES-CCM-16-64-128. One implementation on the PSA crypto API
 * (crypto_psa.c): TF-M on the node, mbedTLS 4 on the gateway host.
 * Keys are raw octets here; protected key storage comes with the
 * identity (doc/security.org, open).
 *
 * All functions return 0 or a negative errno (-EINVAL bad input,
 * -EIO the crypto backend failed, -EBADMSG an AEAD tag that does not
 * verify).
 */

#ifndef ONRP_JOIN_CRYPTO_H_
#define ONRP_JOIN_CRYPTO_H_

#include <stddef.h>
#include <stdint.h>

#define ONRP_JOIN_HASH_LEN  32U /* SHA-256 */
#define ONRP_JOIN_P256_LEN  32U /* a coordinate, a private key, a shared secret */
#define ONRP_JOIN_AEAD_KEY  16U /* AES-CCM-16-64-128 */
#define ONRP_JOIN_AEAD_NONCE 13U
#define ONRP_JOIN_AEAD_TAG  8U

/* One part of a hash input; a hash runs over several in order. */
struct onrp_join_part {
	const uint8_t *p;
	size_t len;
};

int onrp_join_crypto_init(void);

int onrp_join_sha256(const struct onrp_join_part *parts, size_t n,
		     uint8_t out[ONRP_JOIN_HASH_LEN]);

/* HMAC-SHA-256: HKDF-Extract (salt as the key) and the base of Expand. */
int onrp_join_hmac_sha256(const uint8_t *key, size_t key_len, const struct onrp_join_part *parts,
			  size_t n, uint8_t out[ONRP_JOIN_HASH_LEN]);

/* HKDF-Expand (RFC 5869) with SHA-256, up to 255 * 32 octets. */
int onrp_join_hkdf_expand(const uint8_t prk[ONRP_JOIN_HASH_LEN], const uint8_t *info,
			  size_t info_len, uint8_t *out, size_t out_len);

/* A new key pair: private key and both coordinates of the public key. */
int onrp_join_p256_keygen(uint8_t sk[ONRP_JOIN_P256_LEN], uint8_t x[ONRP_JOIN_P256_LEN],
			  uint8_t y[ONRP_JOIN_P256_LEN]);

/* The public key of a private key. */
int onrp_join_p256_public(const uint8_t sk[ONRP_JOIN_P256_LEN], uint8_t x[ONRP_JOIN_P256_LEN],
			  uint8_t y[ONRP_JOIN_P256_LEN]);

/* ECDH: the x-coordinate of sk * (x, y). Without y (an EDHOC ephemeral
 * key, RFC 9528 3.7: only x is sent) either y is taken — the x of the
 * result is the same for both. -EINVAL when x is not on the curve. */
int onrp_join_p256_ecdh(const uint8_t sk[ONRP_JOIN_P256_LEN], const uint8_t x[ONRP_JOIN_P256_LEN],
			const uint8_t *y, uint8_t out[ONRP_JOIN_P256_LEN]);

/* One y for x on P-256 (y^2 = x^3 - 3x + b): -EINVAL when there is none. */
int onrp_join_p256_y(const uint8_t x[ONRP_JOIN_P256_LEN], uint8_t y[ONRP_JOIN_P256_LEN]);

/* AES-CCM-16-64-128: out gets the ciphertext and the 8-octet tag. */
int onrp_join_aead_encrypt(const uint8_t key[ONRP_JOIN_AEAD_KEY],
			   const uint8_t nonce[ONRP_JOIN_AEAD_NONCE], const uint8_t *aad,
			   size_t aad_len, const uint8_t *pt, size_t pt_len, uint8_t *out);

/* in: ciphertext and tag (in_len >= 8); out gets in_len - 8 octets. */
int onrp_join_aead_decrypt(const uint8_t key[ONRP_JOIN_AEAD_KEY],
			   const uint8_t nonce[ONRP_JOIN_AEAD_NONCE], const uint8_t *aad,
			   size_t aad_len, const uint8_t *in, size_t in_len, uint8_t *out);

int onrp_join_random(uint8_t *out, size_t len);

#endif /* ONRP_JOIN_CRYPTO_H_ */
