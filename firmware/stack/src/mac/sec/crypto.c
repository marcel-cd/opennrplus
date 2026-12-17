// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * AES-128 modes of MAC security mode 1 (TS 103 636-4 cl. 5.9.1): key
 * import and check value, CMAC (NIST SP 800-38B, the MIC of cl.
 * 5.9.1.2) and CTR (SP 800-38A, the ciphering of cl. 5.9.1.3) on the
 * block cipher of aes.h. Mode 1 uses "two keys, one for integrity
 * protection and another for encryption" (cl. 5.9.1.1). Plain C,
 * interrupt safe (crypto.h).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/sec.h>

#include "aes.h"
#include "crypto.h"

/* x ^= y over n octets, four at a time where possible (memcpy: no
 * alignment assumed; compilers turn it into word loads). */
static void xor_into(uint8_t *x, const uint8_t *y, size_t n)
{
	size_t i = 0;

	for (; i + 4 <= n; i += 4) {
		uint32_t a, b;

		memcpy(&a, &x[i], 4);
		memcpy(&b, &y[i], 4);
		a ^= b;
		memcpy(&x[i], &a, 4);
	}
	for (; i < n; i++) {
		x[i] ^= y[i];
	}
}

/* SP 800-38B 6.1: shift left by one bit, xor R_128 = 0x87 into the last
 * octet if the first bit was set (without a branch on it). */
static void dbl(uint8_t out[16], const uint8_t in[16])
{
	uint8_t msb = (uint8_t)(in[0] >> 7);

	for (unsigned int i = 0; i < 15; i++) {
		out[i] = (uint8_t)((in[i] << 1) | (in[i + 1] >> 7));
	}
	out[15] = (uint8_t)(((unsigned int)in[15] << 1) ^ (0x87U & (0U - msb)));
}

int onrp_sec_keys_import(struct onrp_sec_keys *k, const uint8_t integrity_key[16],
			  const uint8_t cipher_key[16])
{
	uint8_t l[ONRP_SEC_AES_BLOCK] = {0};

	if (k == NULL || integrity_key == NULL || cipher_key == NULL) {
		return -EINVAL;
	}
	onrp_sec_aes_expand(&k->integrity, integrity_key);
	onrp_sec_aes_expand(&k->cipher, cipher_key);
	/* SP 800-38B 6.1: L = CIPH_K(0^128), K1 = dbl(L), K2 = dbl(K1) —
	 * here, so a MIC costs no extra block. */
	onrp_sec_aes_encrypt(&k->integrity, l, l);
	dbl(k->cmac_k1, l);
	dbl(k->cmac_k2, k->cmac_k1);
	k->ready = true;
	return 0;
}

void onrp_sec_keys_destroy(struct onrp_sec_keys *k)
{
	if (k != NULL) {
		memset(k, 0, sizeof(*k));
	}
}

void onrp_sec_key_check_value(const uint8_t key[16], uint8_t kcv[ONRP_SEC_KCV_LEN])
{
	struct onrp_sec_aes_key k;
	uint8_t block[ONRP_SEC_AES_BLOCK] = {0};

	onrp_sec_aes_expand(&k, key);
	onrp_sec_aes_encrypt(&k, block, block);
	memcpy(kcv, block, ONRP_SEC_KCV_LEN);
	/* The expanded key and the full block stay out of the stack. */
	memset(&k, 0, sizeof(k));
	memset(block, 0, sizeof(block));
}

int onrp_sec_crypto_cmac(const struct onrp_sec_keys *k, const uint8_t *data, size_t len,
			 uint8_t mac[16])
{
	uint8_t x[ONRP_SEC_AES_BLOCK] = {0};

	if (!k->ready) {
		return -EIO;
	}
	/* SP 800-38B 6.2: C_i = CIPH_K(C_i-1 xor M_i), all but the last block. */
	for (; len > ONRP_SEC_AES_BLOCK; len -= ONRP_SEC_AES_BLOCK, data += ONRP_SEC_AES_BLOCK) {
		xor_into(x, data, ONRP_SEC_AES_BLOCK);
		onrp_sec_aes_encrypt(&k->integrity, x, x);
	}
	/* The last block: complete → xor K1; partial or empty → padded
	 * with 10…0 and xor K2. */
	xor_into(x, data, len);
	if (len == ONRP_SEC_AES_BLOCK) {
		xor_into(x, k->cmac_k1, ONRP_SEC_AES_BLOCK);
	} else {
		x[len] ^= 0x80;
		xor_into(x, k->cmac_k2, ONRP_SEC_AES_BLOCK);
	}
	onrp_sec_aes_encrypt(&k->integrity, x, mac);
	return 0;
}

int onrp_sec_crypto_ctr(const struct onrp_sec_keys *k, const uint8_t iv[16], uint8_t *data,
			size_t len)
{
	uint8_t ctr[ONRP_SEC_AES_BLOCK], ks[ONRP_SEC_AES_BLOCK];

	if (!k->ready) {
		return -EIO;
	}
	memcpy(ctr, iv, sizeof(ctr));
	while (len > 0) {
		size_t n = len < ONRP_SEC_AES_BLOCK ? len : ONRP_SEC_AES_BLOCK;

		onrp_sec_aes_encrypt(&k->cipher, ctr, ks);
		xor_into(data, ks, n);
		data += n;
		len -= n;
		/* SP 800-38A B.1: the whole block as one big-endian counter
		 * (sec.c: the same as the 20-bit block counter of Table
		 * 5.9.1.3-1 for any PDU length used here). */
		for (unsigned int i = ONRP_SEC_AES_BLOCK; i-- > 0;) {
			if (++ctr[i] != 0) {
				break;
			}
		}
	}
	return 0;
}
