// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* A backup's file — see backup_crypt.h. Every key is imported as a
 * volatile key for one operation and destroyed after it; the derived key
 * is wiped. */

#include "backup_crypt.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psa/crypto.h>

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

#define HEADER    "ONRP-BACKUP 1 "
#define HASH_LEN  32U
#define YIELD_N   1000U
#define FRAME_MIN (BACKUP_SALT_LEN + BACKUP_NONCE_LEN + BACKUP_TAG_LEN)

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t backup_file_max(size_t plain_len)
{
	size_t raw = FRAME_MIN + plain_len;

	return sizeof(HEADER) + 10U + 1U + (raw + 2U) / 3U * 4U + 2U;
}

static size_t b64_encode(const uint8_t *in, size_t len, char *out)
{
	size_t o = 0;

	for (size_t i = 0; i < len; i += 3U) {
		uint32_t v = (uint32_t)in[i] << 16;

		v |= i + 1U < len ? (uint32_t)in[i + 1U] << 8 : 0U;
		v |= i + 2U < len ? in[i + 2U] : 0U;
		out[o++] = B64[(v >> 18) & 63U];
		out[o++] = B64[(v >> 12) & 63U];
		out[o++] = i + 1U < len ? B64[(v >> 6) & 63U] : '=';
		out[o++] = i + 2U < len ? B64[v & 63U] : '=';
	}
	return o;
}

/* Base64 with white space anywhere; -1 if it is none or does not fit. */
static long b64_decode(const char *in, size_t len, uint8_t *out, size_t cap)
{
	uint32_t v = 0;
	size_t o = 0;
	unsigned int n = 0, pad = 0;

	for (size_t i = 0; i < len; i++) {
		const char *at = strchr(B64, in[i]);

		if (in[i] == ' ' || in[i] == '\t' || in[i] == '\r' || in[i] == '\n') {
			continue;
		}
		if (in[i] == '=') {
			if (++pad > 2U) {
				return -1; /* a group ends with two at most */
			}
		} else if (in[i] == '\0' || at == NULL || pad > 0U) {
			return -1;
		}
		v = (v << 6) | (in[i] == '=' ? 0U : (uint32_t)(at - B64));
		if (++n == 4U) {
			for (unsigned int k = 0; k < 3U - pad; k++) {
				if (o >= cap) {
					return -1;
				}
				out[o++] = (uint8_t)(v >> (16U - 8U * k));
			}
			n = 0;
			v = 0;
		}
	}
	return n == 0U && pad <= 2U ? (long)o : -1;
}

int backup_kdf(const char *pass, const uint8_t *salt, size_t salt_len, uint32_t iterations,
	       uint8_t key[BACKUP_KEY_LEN])
{
	const psa_algorithm_t alg = PSA_ALG_HMAC(PSA_ALG_SHA_256);
	psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
	psa_key_id_t id = PSA_KEY_ID_NULL;
	size_t pass_len = strnlen(pass, BACKUP_PASS_MAX + 1U);
	uint8_t first[64], u[HASH_LEN], w[HASH_LEN];
	size_t n = 0;
	psa_status_t st;

	if (pass_len == 0U || pass_len > BACKUP_PASS_MAX || iterations == 0U ||
	    salt_len > sizeof(first) - 4U) {
		return -EINVAL;
	}
	psa_set_key_type(&a, PSA_KEY_TYPE_HMAC);
	psa_set_key_bits(&a, PSA_BYTES_TO_BITS(pass_len));
	psa_set_key_usage_flags(&a, PSA_KEY_USAGE_SIGN_MESSAGE);
	psa_set_key_algorithm(&a, alg);
	st = psa_import_key(&a, (const uint8_t *)pass, pass_len, &id);
	/* U1 = PRF(P, S || INT(1)); Ui = PRF(P, Ui-1); T1 = U1 ^ ... ^ Uc. */
	memcpy(first, salt, salt_len);
	memcpy(&first[salt_len], "\x00\x00\x00\x01", 4);
	if (st == PSA_SUCCESS) {
		st = psa_mac_compute(id, alg, first, salt_len + 4U, u, sizeof(u), &n);
	}
	memcpy(key, u, BACKUP_KEY_LEN);
	for (uint32_t i = 1; st == PSA_SUCCESS && i < iterations; i++) {
		st = psa_mac_compute(id, alg, u, sizeof(u), w, sizeof(w), &n);
		for (size_t k = 0; k < BACKUP_KEY_LEN; k++) {
			u[k] = w[k];
			key[k] ^= w[k];
		}
#ifdef ESP_PLATFORM
		if (i % YIELD_N == 0U) {
			vTaskDelay(1);
		}
#endif
	}
	(void)psa_destroy_key(id);
	memset(u, 0, sizeof(u));
	memset(w, 0, sizeof(w));
	if (st != PSA_SUCCESS) {
		memset(key, 0, BACKUP_KEY_LEN);
		return -EIO;
	}
	return 0;
}

/* AES-256-GCM, one way or the other: in -> out (+/- the tag). */
static int gcm(bool seal, const uint8_t key[BACKUP_KEY_LEN], const uint8_t *nonce,
	       const uint8_t *in, size_t len, uint8_t *out, size_t cap, size_t *out_len)
{
	psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
	psa_key_id_t id = PSA_KEY_ID_NULL;
	psa_status_t st;

	psa_set_key_type(&a, PSA_KEY_TYPE_AES);
	psa_set_key_bits(&a, 256);
	psa_set_key_usage_flags(&a, seal ? PSA_KEY_USAGE_ENCRYPT : PSA_KEY_USAGE_DECRYPT);
	psa_set_key_algorithm(&a, PSA_ALG_GCM);
	st = psa_import_key(&a, key, BACKUP_KEY_LEN, &id);
	if (st == PSA_SUCCESS && seal) {
		st = psa_aead_encrypt(id, PSA_ALG_GCM, nonce, BACKUP_NONCE_LEN, NULL, 0, in, len,
				      out, cap, out_len);
	} else if (st == PSA_SUCCESS) {
		st = psa_aead_decrypt(id, PSA_ALG_GCM, nonce, BACKUP_NONCE_LEN, NULL, 0, in, len,
				      out, cap, out_len);
	}
	(void)psa_destroy_key(id);
	return st == PSA_SUCCESS                 ? 0
	       : st == PSA_ERROR_INVALID_SIGNATURE ? -EBADMSG
	       : st == PSA_ERROR_BUFFER_TOO_SMALL  ? -ENOSPC
						   : -EIO;
}

int backup_seal(const uint8_t *plain, size_t len, const char *pass, uint32_t iterations,
		const uint8_t salt[BACKUP_SALT_LEN], const uint8_t nonce[BACKUP_NONCE_LEN],
		char *out, size_t cap, size_t *out_len)
{
	size_t raw_len = FRAME_MIN + len, n = 0;
	uint8_t key[BACKUP_KEY_LEN];
	uint8_t *raw;
	int head, err;

	if (cap < backup_file_max(len)) {
		return -ENOSPC;
	}
	raw = malloc(raw_len);
	if (raw == NULL) {
		return -ENOMEM;
	}
	memcpy(raw, salt, BACKUP_SALT_LEN);
	memcpy(&raw[BACKUP_SALT_LEN], nonce, BACKUP_NONCE_LEN);
	err = backup_kdf(pass, salt, BACKUP_SALT_LEN, iterations, key);
	if (err == 0) {
		err = gcm(true, key, nonce, plain, len, &raw[BACKUP_SALT_LEN + BACKUP_NONCE_LEN],
			  len + BACKUP_TAG_LEN, &n);
	}
	memset(key, 0, sizeof(key));
	if (err == 0) {
		head = snprintf(out, cap, HEADER "%u\n", (unsigned int)iterations);
		n = (size_t)head + b64_encode(raw, raw_len, &out[head]);
		out[n++] = '\n';
		out[n] = '\0';
		*out_len = n;
	}
	memset(raw, 0, raw_len);
	free(raw);
	return err;
}

int backup_open(const char *file, size_t len, const char *pass, uint8_t *plain, size_t cap,
		size_t *plain_len)
{
	const char *nl = memchr(file, '\n', len);
	size_t body_len, raw_cap;
	uint8_t key[BACKUP_KEY_LEN];
	unsigned long iterations = 0;
	const char *p, *eol;
	uint8_t *raw;
	long raw_len;
	int err;

	if (nl == NULL || len < sizeof(HEADER) || memcmp(file, HEADER, sizeof(HEADER) - 1U) != 0) {
		return -EINVAL;
	}
	/* The count: digits up to the end of the first line, nothing else.
	 * The file has no NUL behind it, so no function that reads a text. */
	p = &file[sizeof(HEADER) - 1U];
	eol = nl > p && nl[-1] == '\r' ? nl - 1 : nl;
	if (p == eol) {
		return -EINVAL;
	}
	for (; p < eol; p++) {
		if (*p < '0' || *p > '9' || iterations > BACKUP_ITERATIONS_MAX) {
			return -EINVAL;
		}
		iterations = iterations * 10UL + (unsigned long)(*p - '0');
	}
	if (iterations == 0UL || iterations > BACKUP_ITERATIONS_MAX) {
		return -EINVAL;
	}
	body_len = len - (size_t)(nl + 1 - file);
	raw_cap = body_len / 4U * 3U + 3U;
	raw = malloc(raw_cap);
	if (raw == NULL) {
		return -ENOMEM;
	}
	raw_len = b64_decode(nl + 1, body_len, raw, raw_cap);
	if (raw_len < (long)FRAME_MIN) {
		free(raw);
		return -EINVAL;
	}
	err = backup_kdf(pass, raw, BACKUP_SALT_LEN, (uint32_t)iterations, key);
	if (err == 0) {
		err = gcm(false, key, &raw[BACKUP_SALT_LEN], &raw[BACKUP_SALT_LEN + BACKUP_NONCE_LEN],
			  (size_t)raw_len - BACKUP_SALT_LEN - BACKUP_NONCE_LEN, plain, cap, plain_len);
	}
	memset(key, 0, sizeof(key));
	memset(raw, 0, raw_cap);
	free(raw);
	return err;
}
