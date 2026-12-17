// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * upd_crypt.h on nrf_oberon (nrfxlib), in the application image: the
 * node's backend. TF-M's minimal profile offers random numbers and
 * hashing only, so AES-GCM runs here in software, as the join's
 * AES-CCM does (doc/join/library.org) (impl.). The contexts are static:
 * one operation at a time, the update's thread; each is wiped when it
 * ends.
 */

#include <errno.h>
#include <string.h>

#include <ocrypto_aes_gcm.h>
#include <ocrypto_sha256.h>

#include "upd_crypt.h"

static ocrypto_aes_gcm_ctx gcm;
static ocrypto_sha256_ctx sha;

int upd_gcm_start(const uint8_t key[UPD_KEY_LEN], const uint8_t nonce[UPD_NONCE_LEN],
		  const uint8_t *aad, size_t aad_len)
{
	ocrypto_aes_gcm_init(&gcm, key, UPD_KEY_LEN, nonce);
	if (aad_len != 0U) {
		ocrypto_aes_gcm_update_aad(&gcm, aad, aad_len);
	}
	return 0;
}

int upd_gcm_dec(const uint8_t *in, uint8_t *out, size_t len)
{
	ocrypto_aes_gcm_update_dec(&gcm, out, in, len);
	return 0;
}

int upd_gcm_check(const uint8_t tag[UPD_TAG_LEN])
{
	int r = ocrypto_aes_gcm_final_dec(&gcm, tag, UPD_TAG_LEN);

	memset(&gcm, 0, sizeof(gcm));
	return r == 0 ? 0 : -EACCES;
}

void upd_gcm_abort(void)
{
	memset(&gcm, 0, sizeof(gcm));
}

int upd_gcm_tag_empty(const uint8_t key[UPD_KEY_LEN], const uint8_t nonce[UPD_NONCE_LEN],
		      const uint8_t *aad, size_t aad_len, uint8_t tag[UPD_TAG_LEN])
{
	ocrypto_aes_gcm_init(&gcm, key, UPD_KEY_LEN, nonce);
	if (aad_len != 0U) {
		ocrypto_aes_gcm_update_aad(&gcm, aad, aad_len);
	}
	ocrypto_aes_gcm_final_enc(&gcm, tag, UPD_TAG_LEN);
	memset(&gcm, 0, sizeof(gcm));
	return 0;
}

void upd_sha_start(void)
{
	ocrypto_sha256_init(&sha);
}

void upd_sha_add(const uint8_t *data, size_t len)
{
	ocrypto_sha256_update(&sha, data, len);
}

void upd_sha_end(uint8_t out[UPD_HASH_LEN])
{
	ocrypto_sha256_final(&sha, out);
	memset(&sha, 0, sizeof(sha));
}
