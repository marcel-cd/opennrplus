// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * crypto.h against RFC 9529 trace 2: point decompression, public key
 * from private key, the three ECDH secrets, HKDF Extract / Expand and
 * AES-CCM-16-64-128.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/crypto.h>

#include "rfc9529_trace2.h"

static void *setup(void)
{
	zassert_ok(onrp_join_crypto_init());
	return NULL;
}

ZTEST(join_crypto, test_p256_y)
{
	uint8_t y[32], x7[32] = {0};

	zassert_ok(onrp_join_p256_y(T2_G_X, y));
	zassert_mem_equal(y, T2_G_X_Y, 32);
	zassert_ok(onrp_join_p256_y(T2_G_Y, y));
	zassert_mem_equal(y, T2_G_Y_Y, 32);
	x7[31] = 7; /* x = 7 is not on P-256 */
	zassert_equal(onrp_join_p256_y(x7, y), -EINVAL);
}

ZTEST(join_crypto, test_public)
{
	uint8_t x[32], y[32];

	zassert_ok(onrp_join_p256_public(T2_X, x, y));
	zassert_mem_equal(x, T2_G_X, 32);
	zassert_ok(onrp_join_p256_public(T2_SK_R, x, y));
	zassert_mem_equal(x, T2_PK_R_X, 32);
	zassert_mem_equal(y, T2_PK_R_Y, 32);
}

ZTEST(join_crypto, test_ecdh)
{
	uint8_t s[32];

	/* G_XY both ways, the peer's y left to the decompression. */
	zassert_ok(onrp_join_p256_ecdh(T2_Y, T2_G_X, NULL, s));
	zassert_mem_equal(s, T2_G_XY, 32);
	zassert_ok(onrp_join_p256_ecdh(T2_X, T2_G_Y, NULL, s));
	zassert_mem_equal(s, T2_G_XY, 32);
	/* G_RX: the Initiator with the Responder's static key (x and y). */
	zassert_ok(onrp_join_p256_ecdh(T2_X, T2_PK_R_X, T2_PK_R_Y, s));
	zassert_mem_equal(s, T2_G_RX, 32);
	zassert_ok(onrp_join_p256_ecdh(T2_SK_R, T2_G_X, NULL, s));
	zassert_mem_equal(s, T2_G_RX, 32);
	/* G_IY */
	zassert_ok(onrp_join_p256_ecdh(T2_SK_I, T2_G_Y, NULL, s));
	zassert_mem_equal(s, T2_G_IY, 32);
	zassert_ok(onrp_join_p256_ecdh(T2_Y, T2_PK_I_X, T2_PK_I_Y, s));
	zassert_mem_equal(s, T2_G_IY, 32);
}

ZTEST(join_crypto, test_hkdf)
{
	uint8_t prk[32], salt[32], info[37] = {0x01, 0x58, 0x20};
	const struct onrp_join_part g_xy = {T2_G_XY, sizeof(T2_G_XY)};

	/* PRK_2e = Extract(TH_2, G_XY) */
	zassert_ok(onrp_join_hmac_sha256(T2_TH_2, 32, &g_xy, 1, prk));
	zassert_mem_equal(prk, T2_PRK_2E, 32);
	/* SALT_3e2m = Expand(PRK_2e, (1, h'TH_2', 32)) */
	memcpy(&info[3], T2_TH_2, 32);
	info[35] = 0x18;
	info[36] = 0x20;
	zassert_ok(onrp_join_hkdf_expand(T2_PRK_2E, info, sizeof(info), salt, sizeof(salt)));
	zassert_mem_equal(salt, T2_SALT_3E2M, 32);
}

ZTEST(join_crypto, test_aead)
{
	uint8_t ct[sizeof(T2_PLAINTEXT_3) + 8], pt[sizeof(T2_PLAINTEXT_3)];

	zassert_equal(sizeof(ct), sizeof(T2_CIPHERTEXT_3));
	zassert_ok(onrp_join_aead_encrypt(T2_K_3, T2_IV_3, T2_A_3, sizeof(T2_A_3), T2_PLAINTEXT_3,
					  sizeof(T2_PLAINTEXT_3), ct));
	zassert_mem_equal(ct, T2_CIPHERTEXT_3, sizeof(ct));
	zassert_ok(onrp_join_aead_decrypt(T2_K_3, T2_IV_3, T2_A_3, sizeof(T2_A_3), ct, sizeof(ct),
					  pt));
	zassert_mem_equal(pt, T2_PLAINTEXT_3, sizeof(pt));
	ct[0] ^= 1U;
	zassert_equal(onrp_join_aead_decrypt(T2_K_3, T2_IV_3, T2_A_3, sizeof(T2_A_3), ct,
					     sizeof(ct), pt),
		      -EBADMSG);
}

ZTEST(join_crypto, test_keygen)
{
	uint8_t sk[32], x[32], y[32], x2[32], y2[32], s1[32], s2[32];

	zassert_ok(onrp_join_p256_keygen(sk, x, y));
	zassert_ok(onrp_join_p256_public(sk, x2, y2));
	zassert_mem_equal(x, x2, 32);
	zassert_mem_equal(y, y2, 32);
	/* A fresh pair agrees with a trace key both ways. */
	zassert_ok(onrp_join_p256_ecdh(sk, T2_G_Y, NULL, s1));
	zassert_ok(onrp_join_p256_ecdh(T2_Y, x, NULL, s2));
	zassert_mem_equal(s1, s2, 32);
}

ZTEST_SUITE(join_crypto, NULL, setup, NULL, NULL, NULL);
