// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A backup's file (doc/gateway/network-owner.org, Backup): a first line
 * "ONRP-BACKUP 1 <iterations>", then the base64 of
 *   salt (16) | nonce (12) | ciphertext | tag (16)
 * on one line: AES-256-GCM (no associated data) under a key made of the
 * passphrase by PBKDF2-HMAC-SHA256 (RFC 8018 5.2) with that salt and that
 * many iterations. On the PSA crypto API: mbedTLS 4 / TF-PSA-Crypto on
 * the gateway host, mbedTLS 3.6 or later on the PC for the tests
 * (test/t_backup.c). psa_crypto_init() is the caller's.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#define BACKUP_ITERATIONS     50000U   /* what this firmware writes */
#define BACKUP_ITERATIONS_MAX 1000000U /* what it reads: a file's own count, bounded */
#define BACKUP_SALT_LEN       16U
#define BACKUP_NONCE_LEN      12U
#define BACKUP_TAG_LEN        16U
#define BACKUP_KEY_LEN        32U
#define BACKUP_PASS_MAX       128U /* octets of a passphrase */

/* The longest file of a plaintext of plain_len octets, with its NUL. */
size_t backup_file_max(size_t plain_len);

/* PBKDF2-HMAC-SHA256 (RFC 8018 5.2) of pass, one block: the 32-octet key.
 * 0; -EINVAL an empty or too long passphrase, no iteration; -EIO the
 * crypto failed. On the gateway it lets the other tasks run every 1000
 * iterations (the watchdog of the idle task). */
int backup_kdf(const char *pass, const uint8_t *salt, size_t salt_len, uint32_t iterations,
	       uint8_t key[BACKUP_KEY_LEN]);

/* The file of plain into out (NUL-terminated, *out_len without it).
 * salt and nonce: random, the caller's. 0; -ENOSPC cap below
 * backup_file_max(); what backup_kdf() returns; -EIO. */
int backup_seal(const uint8_t *plain, size_t len, const char *pass, uint32_t iterations,
		const uint8_t salt[BACKUP_SALT_LEN], const uint8_t nonce[BACKUP_NONCE_LEN],
		char *out, size_t cap, size_t *out_len);

/* A file back into its plaintext (plain: cap octets, the file's base64
 * part needs no more than its length * 3 / 4). 0; -EINVAL not such a
 * file (its first line, its base64, its length, iterations outside
 * 1..BACKUP_ITERATIONS_MAX); -EBADMSG the passphrase does not open it, or
 * it was changed; -ENOSPC; -EIO. */
int backup_open(const char *file, size_t len, const char *pass, uint8_t *plain, size_t cap,
		size_t *plain_len);
