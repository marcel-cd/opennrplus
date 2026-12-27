// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A stand-in for the crypto backend (crypto.h), only for the robustness
 * tests with random input on the PC. It is no cryptography: it gives both
 * sides of a join the same keys, refuses a tag or a MAC that was not made
 * with the key, is quick, and does the same at every run.
 *
 *   SHA-256, HMAC   a checksum of 32 octets, keyed for the HMAC
 *   P-256           the public x is the private key, y a checksum of x;
 *                   the shared secret a checksum of both private keys.
 *                   No point: an x that begins with 0xFF, or a y that is
 *                   not the one of its x
 *   AES-CCM         xor with a checksum of key and nonce; the tag a
 *                   checksum of key, nonce, additional data and plaintext
 *   random numbers  a counter (fuzz_random_seed())
 *
 * In place of src/crypto/crypto_psa.c. hkdf.c runs on this HMAC; p256.c
 * is not called from here (it has its own target, fuzz_p256.c).
 */

#include <errno.h>
#include <string.h>

#include <onrp/join/crypto.h>

#include "fuzz_common.h"

#define LANES 4

/* Four FNV-1a sums over the same octets, each from another start. */
struct sum {
	uint64_t h[LANES];
};

static void sum_start(struct sum *s, uint8_t what)
{
	for (int i = 0; i < LANES; i++) {
		s->h[i] = 0xcbf29ce484222325ULL + 0x9e3779b97f4a7c15ULL * (uint64_t)(i + 1) + what;
	}
}

FUZZ_NOT_FOLLOWED static void sum_add(struct sum *s, const uint8_t *p, size_t n)
{
	for (int i = 0; i < LANES; i++) {
		uint64_t h = s->h[i];

		for (size_t k = 0; k < n; k++) {
			h = (h ^ p[k]) * 0x100000001b3ULL;
		}
		s->h[i] = h;
	}
}

static void sum_end(const struct sum *s, uint8_t out[ONRP_JOIN_HASH_LEN])
{
	for (int i = 0; i < LANES; i++) {
		uint64_t h = s->h[i];

		h = (h ^ (h >> 32)) * 0xd6e8feb86659fd93ULL; /* the high bits into the low ones */
		h ^= h >> 29;
		for (int k = 0; k < 8; k++) {
			out[8 * i + k] = (uint8_t)(h >> (8 * k));
		}
	}
}

int onrp_join_crypto_init(void)
{
	return 0;
}

int onrp_join_sha256(const struct onrp_join_part *parts, size_t n,
		     uint8_t out[ONRP_JOIN_HASH_LEN])
{
	struct sum s;

	sum_start(&s, 'H');
	for (size_t i = 0; i < n; i++) {
		sum_add(&s, parts[i].p, parts[i].len);
	}
	sum_end(&s, out);
	return 0;
}

int onrp_join_hmac_sha256(const uint8_t *key, size_t key_len, const struct onrp_join_part *parts,
			  size_t n, uint8_t out[ONRP_JOIN_HASH_LEN])
{
	static const uint8_t zeros[64];
	struct sum s;

	if (key_len > sizeof(zeros)) {
		return -EINVAL;
	}
	sum_start(&s, 'M');
	sum_add(&s, key, key_len); /* padded with zeros to one block, as HMAC does */
	sum_add(&s, zeros, sizeof(zeros) - key_len);
	for (size_t i = 0; i < n; i++) {
		sum_add(&s, parts[i].p, parts[i].len);
	}
	sum_end(&s, out);
	return 0;
}

static void y_of(const uint8_t x[ONRP_JOIN_P256_LEN], uint8_t y[ONRP_JOIN_P256_LEN])
{
	struct sum s;

	sum_start(&s, 'Y');
	sum_add(&s, x, ONRP_JOIN_P256_LEN);
	sum_end(&s, y);
}

int onrp_join_p256_public(const uint8_t sk[ONRP_JOIN_P256_LEN], uint8_t x[ONRP_JOIN_P256_LEN],
			  uint8_t y[ONRP_JOIN_P256_LEN])
{
	if (sk[0] == 0xFFU || fuzz_all_zero(sk, ONRP_JOIN_P256_LEN)) {
		return -EINVAL;
	}
	memcpy(x, sk, ONRP_JOIN_P256_LEN);
	y_of(x, y);
	return 0;
}

int onrp_join_p256_keygen(uint8_t sk[ONRP_JOIN_P256_LEN], uint8_t x[ONRP_JOIN_P256_LEN],
			  uint8_t y[ONRP_JOIN_P256_LEN])
{
	(void)onrp_join_random(sk, ONRP_JOIN_P256_LEN);
	sk[0] &= 0x7FU;
	sk[ONRP_JOIN_P256_LEN - 1U] |= 1U;
	return onrp_join_p256_public(sk, x, y);
}

int onrp_join_p256_ecdh(const uint8_t sk[ONRP_JOIN_P256_LEN], const uint8_t x[ONRP_JOIN_P256_LEN],
			const uint8_t *y, uint8_t out[ONRP_JOIN_P256_LEN])
{
	uint8_t both[ONRP_JOIN_P256_LEN];
	struct sum s;

	if (x[0] == 0xFFU) {
		return -EINVAL;
	}
	if (y != NULL) {
		y_of(x, both);
		if (memcmp(both, y, sizeof(both)) != 0) {
			return -EINVAL;
		}
	}
	for (size_t i = 0; i < sizeof(both); i++) {
		both[i] = sk[i] ^ x[i];
	}
	sum_start(&s, 'D');
	sum_add(&s, both, sizeof(both));
	sum_end(&s, out);
	return 0;
}

/* Octets i.. of the key stream of a key and a nonce. */
FUZZ_NOT_FOLLOWED static void stream(const uint8_t key[ONRP_JOIN_AEAD_KEY],
		   const uint8_t nonce[ONRP_JOIN_AEAD_NONCE], const uint8_t *in, size_t len,
		   uint8_t *out)
{
	uint8_t block[ONRP_JOIN_HASH_LEN];

	for (size_t i = 0; i < len; i++) {
		if (i % sizeof(block) == 0U) {
			const uint8_t count = (uint8_t)(i / sizeof(block));
			struct sum s;

			sum_start(&s, 'S');
			sum_add(&s, key, ONRP_JOIN_AEAD_KEY);
			sum_add(&s, nonce, ONRP_JOIN_AEAD_NONCE);
			sum_add(&s, &count, 1);
			sum_end(&s, block);
		}
		out[i] = in[i] ^ block[i % sizeof(block)];
	}
}

static void tag_of(const uint8_t key[ONRP_JOIN_AEAD_KEY], const uint8_t nonce[ONRP_JOIN_AEAD_NONCE],
		   const uint8_t *aad, size_t aad_len, const uint8_t *pt, size_t pt_len,
		   uint8_t tag[ONRP_JOIN_AEAD_TAG])
{
	const uint8_t lens[2] = {(uint8_t)aad_len, (uint8_t)(aad_len >> 8)};
	uint8_t all[ONRP_JOIN_HASH_LEN];
	struct sum s;

	sum_start(&s, 'T');
	sum_add(&s, key, ONRP_JOIN_AEAD_KEY);
	sum_add(&s, nonce, ONRP_JOIN_AEAD_NONCE);
	sum_add(&s, lens, sizeof(lens));
	sum_add(&s, aad, aad_len);
	sum_add(&s, pt, pt_len);
	sum_end(&s, all);
	memcpy(tag, all, ONRP_JOIN_AEAD_TAG);
}

int onrp_join_aead_encrypt(const uint8_t key[ONRP_JOIN_AEAD_KEY],
			   const uint8_t nonce[ONRP_JOIN_AEAD_NONCE], const uint8_t *aad,
			   size_t aad_len, const uint8_t *pt, size_t pt_len, uint8_t *out)
{
	tag_of(key, nonce, aad, aad_len, pt, pt_len, &out[pt_len]);
	stream(key, nonce, pt, pt_len, out);
	return 0;
}

int onrp_join_aead_decrypt(const uint8_t key[ONRP_JOIN_AEAD_KEY],
			   const uint8_t nonce[ONRP_JOIN_AEAD_NONCE], const uint8_t *aad,
			   size_t aad_len, const uint8_t *in, size_t in_len, uint8_t *out)
{
	uint8_t tag[ONRP_JOIN_AEAD_TAG], diff = 0;

	if (in_len < ONRP_JOIN_AEAD_TAG) {
		return -EBADMSG;
	}
	stream(key, nonce, in, in_len - ONRP_JOIN_AEAD_TAG, out);
	tag_of(key, nonce, aad, aad_len, out, in_len - ONRP_JOIN_AEAD_TAG, tag);
	for (size_t i = 0; i < sizeof(tag); i++) {
		diff |= tag[i] ^ in[in_len - ONRP_JOIN_AEAD_TAG + i];
	}
	return diff == 0U ? 0 : -EBADMSG;
}

static uint64_t random_at;

void fuzz_random_seed(uint64_t seed)
{
	random_at = seed;
}

int onrp_join_random(uint8_t *out, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		uint64_t z = random_at += 0x9e3779b97f4a7c15ULL; /* splitmix64 */

		z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
		z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
		out[i] = (uint8_t)(z >> 56);
	}
	return 0;
}
