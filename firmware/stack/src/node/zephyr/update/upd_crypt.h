// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update file's crypto (doc/node/update.org, "The update file"):
 * AES-128-GCM decryption in parts, the header in clear as its additional
 * data, and SHA-256 of the unpacked image. One operation of each at a
 * time: the update's own thread. The node's backend is
 * upd_crypt_oberon.c — nrf_oberon in the application, as the join's and
 * the MAC's crypto, since TF-M's minimal profile has no AEAD (impl.);
 * the PC test's is PSA on mbedTLS (tests/update).
 *
 * The key is the caller's: a backend keeps no copy after an operation
 * ends.
 */

#ifndef UPD_CRYPT_H_
#define UPD_CRYPT_H_

#include <stddef.h>
#include <stdint.h>

#define UPD_KEY_LEN   16U /* AES-128 */
#define UPD_NONCE_LEN 12U
#define UPD_TAG_LEN   16U
#define UPD_HASH_LEN  32U /* SHA-256 */

/* Starts a decryption; 0 or < 0. */
int upd_gcm_start(const uint8_t key[UPD_KEY_LEN], const uint8_t nonce[UPD_NONCE_LEN],
		  const uint8_t *aad, size_t aad_len);
/* The next len octets of ciphertext into out (len octets; out != in). */
int upd_gcm_dec(const uint8_t *in, uint8_t *out, size_t len);
/* Ends it: 0 the tag verifies, -EACCES it does not. */
int upd_gcm_check(const uint8_t tag[UPD_TAG_LEN]);
/* Ends it without a check (an error before the tag). */
void upd_gcm_abort(void);
/* The tag of an empty plaintext under key, nonce, aad: the key check
 * value's base (impl., as onrp_ota.py's kcv()). */
int upd_gcm_tag_empty(const uint8_t key[UPD_KEY_LEN], const uint8_t nonce[UPD_NONCE_LEN],
		      const uint8_t *aad, size_t aad_len, uint8_t tag[UPD_TAG_LEN]);

void upd_sha_start(void);
void upd_sha_add(const uint8_t *data, size_t len);
void upd_sha_end(uint8_t out[UPD_HASH_LEN]);

#endif /* UPD_CRYPT_H_ */
