// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * AES-128 block cipher backends (src/mac/sec/aes.h) and the key import
 * of MAC security mode 1. Every backend built into this test runs the
 * FIPS 197 vectors and must match the portable one block for block; on
 * native_sim that is the portable backend alone, an nRF91 build with
 * CONFIG_ONRP_MAC_SEC_AES_OBERON (scenario onrp.mac.oberon) adds
 * nrf_oberon.
 */

#include "util.h"
#include "aes.h"
#include "crypto.h"

struct backend {
	const char *name;
	void (*expand)(struct onrp_sec_aes_key *k, const uint8_t *key);
	void (*encrypt)(const struct onrp_sec_aes_key *k, const uint8_t *in, uint8_t *out);
};

static const struct backend backends[] = {
	{"portable", onrp_sec_aes_soft_expand, onrp_sec_aes_soft_encrypt},
#if defined(CONFIG_ONRP_MAC_SEC_AES_OBERON)
	{"nrf_oberon", onrp_sec_aes_oberon_expand, onrp_sec_aes_oberon_encrypt},
#endif
};

#define N_BACKENDS (sizeof(backends) / sizeof(backends[0]))

static void check_vector(const struct backend *b, const uint8_t key[16], const uint8_t pt[16],
			 const uint8_t ct[16])
{
	struct onrp_sec_aes_key k;
	uint8_t buf[16];

	b->expand(&k, key);
	b->encrypt(&k, pt, buf);
	zassert_mem_equal(buf, ct, 16, "%s", b->name);
	memcpy(buf, pt, 16);
	b->encrypt(&k, buf, buf); /* in place */
	zassert_mem_equal(buf, ct, 16, "%s in place", b->name);
}

ZTEST(mac_aes, test_fips197)
{
	/* FIPS 197 Appendix C.1 (AES-128). */
	const uint8_t k_c1[16] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
				  0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};
	const uint8_t p_c1[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
				  0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
	const uint8_t c_c1[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
				  0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a};
	/* FIPS 197 Appendix B (cipher example). */
	const uint8_t k_b[16] = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
				 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
	const uint8_t p_b[16] = {0x32, 0x43, 0xf6, 0xa8, 0x88, 0x5a, 0x30, 0x8d,
				 0x31, 0x31, 0x98, 0xa2, 0xe0, 0x37, 0x07, 0x34};
	const uint8_t c_b[16] = {0x39, 0x25, 0x84, 0x1d, 0x02, 0xdc, 0x09, 0xfb,
				 0xdc, 0x11, 0x85, 0x97, 0x19, 0x6a, 0x0b, 0x32};

	for (size_t i = 0; i < N_BACKENDS; i++) {
		TC_PRINT("backend %s\n", backends[i].name);
		check_vector(&backends[i], k_c1, p_c1, c_c1);
		check_vector(&backends[i], k_b, p_b, c_b);
	}
}

ZTEST(mac_aes, test_key_schedule)
{
	/* FIPS 197 Appendix A.1: w[4] = a0fafe17, w[43] = b6630ca6 (the
	 * portable backend keeps row 0 in the low octet). */
	const uint8_t key[16] = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
				 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
	struct onrp_sec_aes_key k;

	onrp_sec_aes_soft_expand(&k, key);
	zassert_equal(k.w[4], 0x17fefaa0U);
	zassert_equal(k.w[43], 0xa60c63b6U);
}

static uint32_t xorshift(uint32_t *s)
{
	*s ^= *s << 13;
	*s ^= *s >> 17;
	*s ^= *s << 5;
	return *s;
}

static void fill(uint8_t *p, size_t n, uint32_t *s)
{
	for (size_t i = 0; i < n; i++) {
		p[i] = (uint8_t)xorshift(s);
	}
}

ZTEST(mac_aes, test_backends_agree)
{
	struct onrp_sec_aes_key ref, k;
	uint8_t key[16], in[16], want[16], got[16];
	uint32_t seed = 0x2026u;

	/* Random keys and blocks, each block also through the selected
	 * backend (onrp_sec_aes_encrypt, what crypto.c uses). */
	for (int n = 0; n < 64; n++) {
		fill(key, sizeof(key), &seed);
		onrp_sec_aes_soft_expand(&ref, key);
		for (int m = 0; m < 8; m++) {
			fill(in, sizeof(in), &seed);
			onrp_sec_aes_soft_encrypt(&ref, in, want);
			for (size_t i = 0; i < N_BACKENDS; i++) {
				backends[i].expand(&k, key);
				backends[i].encrypt(&k, in, got);
				zassert_mem_equal(got, want, 16, "%s key %d", backends[i].name, n);
			}
			onrp_sec_aes_expand(&k, key);
			onrp_sec_aes_encrypt(&k, in, got);
			zassert_mem_equal(got, want, 16, "selected backend, key %d", n);
		}
	}
	/* A long chain (each output the next input): any difference sticks. */
	fill(key, sizeof(key), &seed);
	memset(want, 0, sizeof(want));
	onrp_sec_aes_soft_expand(&ref, key);
	for (int n = 0; n < 1000; n++) {
		onrp_sec_aes_soft_encrypt(&ref, want, want);
	}
	for (size_t i = 0; i < N_BACKENDS; i++) {
		memset(got, 0, sizeof(got));
		backends[i].expand(&k, key);
		for (int n = 0; n < 1000; n++) {
			backends[i].encrypt(&k, got, got);
		}
		zassert_mem_equal(got, want, 16, "%s chain", backends[i].name);
	}
}

ZTEST(mac_aes, test_cmac_subkeys)
{
	/* RFC 4493 2.4 (SP 800-38B D.1): subkeys of the example key. */
	const uint8_t key[16] = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
				 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
	const uint8_t k1[16] = {0xfb, 0xee, 0xd6, 0x18, 0x35, 0x71, 0x33, 0x66,
				0x7c, 0x85, 0xe0, 0x8f, 0x72, 0x36, 0xa8, 0xde};
	const uint8_t k2[16] = {0xf7, 0xdd, 0xac, 0x30, 0x6a, 0xe2, 0x66, 0xcc,
				0xf9, 0x0b, 0xc1, 0x1e, 0xe4, 0x6d, 0x51, 0x3b};
	struct onrp_sec_keys keys;

	zassert_ok(onrp_sec_keys_import(&keys, key, key));
	zassert_mem_equal(keys.cmac_k1, k1, 16);
	zassert_mem_equal(keys.cmac_k2, k2, 16);
	onrp_sec_keys_destroy(&keys);
}

ZTEST(mac_aes, test_key_check_value)
{
	/* KCV = the first 3 octets of AES-128(key, 0^128): the zero key
	 * gives 66e94bd4…; for the RFC 4493 key it is L of RFC 4493 2.4
	 * (7df76b0c…); the bench keys of doc/stack/mac.org (cipher, then
	 * integrity) give fde4fb / e53113 (checked with openssl). */
	static const struct {
		uint8_t key[16];
		uint8_t kcv[ONRP_SEC_KCV_LEN];
	} v[] = {
		{{0}, {0x66, 0xe9, 0x4b}},
		{{0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09,
		  0xcf, 0x4f, 0x3c},
		 {0x7d, 0xf7, 0x6b}},
		{{0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc,
		  0xdd, 0xee, 0xff},
		 {0xfd, 0xe4, 0xfb}},
		{{0x0f, 0x0e, 0x0d, 0x0c, 0x0b, 0x0a, 0x09, 0x08, 0x07, 0x06, 0x05, 0x04, 0x03,
		  0x02, 0x01, 0x00},
		 {0xe5, 0x31, 0x13}},
	};
	uint8_t kcv[ONRP_SEC_KCV_LEN];

	for (size_t i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
		onrp_sec_key_check_value(v[i].key, kcv);
		zassert_mem_equal(kcv, v[i].kcv, sizeof(kcv), "vector %u", (unsigned int)i);
	}
}

ZTEST(mac_aes, test_keys_not_imported)
{
	const uint8_t key[16] = {1};
	struct onrp_sec_keys keys;
	uint8_t iv[16] = {0}, buf[16] = {0}, mac[16];

	memset(&keys, 0, sizeof(keys));
	zassert_equal(onrp_sec_crypto_cmac(&keys, buf, sizeof(buf), mac), -EIO);
	zassert_equal(onrp_sec_crypto_ctr(&keys, iv, buf, sizeof(buf)), -EIO);
	zassert_equal(onrp_sec_keys_import(NULL, key, key), -EINVAL);
	zassert_equal(onrp_sec_keys_import(&keys, NULL, key), -EINVAL);
	zassert_equal(onrp_sec_keys_import(&keys, key, NULL), -EINVAL);
	zassert_ok(onrp_sec_keys_import(&keys, key, key));
	zassert_ok(onrp_sec_crypto_cmac(&keys, buf, sizeof(buf), mac));
	onrp_sec_keys_destroy(&keys);
	zassert_equal(onrp_sec_crypto_cmac(&keys, buf, sizeof(buf), mac), -EIO);
	zassert_equal(onrp_sec_crypto_ctr(&keys, iv, buf, sizeof(buf)), -EIO);
}

ZTEST_SUITE(mac_aes, NULL, NULL, NULL, NULL, NULL);
