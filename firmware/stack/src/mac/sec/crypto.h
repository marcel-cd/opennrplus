// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * AES-128 modes of MAC security mode 1 — internal, not an API.
 *
 * CMAC and CTR (crypto.c) on the expanded keys of struct onrp_sec_keys
 * (onrp_sec_keys_import()), over the block cipher backend of aes.h.
 * Plain C: no lock, no allocation, no blocking, a few dozen octets of
 * stack — callable from interrupt context (doc/stack/mac.org, "Crypto
 * for MAC security").
 */

#ifndef ONRP_MAC_SEC_CRYPTO_H_
#define ONRP_MAC_SEC_CRYPTO_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/sec.h>

/* Full 16-octet AES-CMAC (NIST SP 800-38B) of data with the integrity
 * key. 0, or -EIO if k holds no keys. */
int onrp_sec_crypto_cmac(const struct onrp_sec_keys *k, const uint8_t *data, size_t len,
			 uint8_t mac[16]);

/* AES-CTR in place with the cipher key, initial counter block iv, the
 * counter incremented per 16-octet block (big endian, SP 800-38A B.1).
 * 0, or -EIO if k holds no keys. */
int onrp_sec_crypto_ctr(const struct onrp_sec_keys *k, const uint8_t iv[16], uint8_t *data,
			size_t len);

#endif /* ONRP_MAC_SEC_CRYPTO_H_ */
