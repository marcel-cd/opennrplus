// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Crypto backend of MAC security mode 1 — internal, not an API.
 *
 * Two AES-128 primitives on keys referenced by handle (struct
 * onrp_sec_keys, imported with onrp_sec_keys_import()). crypto_psa.c
 * implements them with the PSA Crypto API (TF-M / nrf_security on the
 * nRF91, Mbed TLS on native_sim); another backend (e.g. a software AES
 * for the HARQ interrupt path, doc/stack/mac.md) only has to provide
 * these and the key functions of onrp/mac/sec.h.
 */

#ifndef ONRP_MAC_SEC_CRYPTO_H_
#define ONRP_MAC_SEC_CRYPTO_H_

#include <stddef.h>
#include <stdint.h>

/* Full 16-octet AES-CMAC (NIST SP 800-38B) of data. 0 or -EIO. */
int onrp_sec_crypto_cmac(uint32_t key, const uint8_t *data, size_t len, uint8_t mac[16]);

/* AES-CTR in place, initial counter block iv, the counter incremented
 * per 16-octet block (big endian). 0 or -EIO. */
int onrp_sec_crypto_ctr(uint32_t key, const uint8_t iv[16], uint8_t *data, size_t len);

#endif /* ONRP_MAC_SEC_CRYPTO_H_ */
