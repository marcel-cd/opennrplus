// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * AES-128 block cipher backend on Nordic's nrf_oberon library (ocrypto,
 * nrfxlib), CONFIG_ONRP_MAC_SEC_AES_OBERON. A software library linked
 * into the application image: no TF-M, no PSA, no lock (aes.h). Its AES
 * is bitsliced, without tables: constant time.
 *
 * The expanded key is ocrypto's ECB encryption context, kept in the
 * words of struct onrp_sec_aes_key; only the library touches it.
 * ocrypto_aes_ecb_update_enc() takes the context non-const but only
 * reads it (checked in the disassembly of nrf_oberon 3.0.19), so one key
 * may be used from a thread and an interrupt at the same time.
 */

#include <stdint.h>

#include <ocrypto_aes_ecb.h>
#include <ocrypto_aes_key.h>

#include "aes.h"

_Static_assert(sizeof(ocrypto_aes_ecb_ctx) <= sizeof(struct onrp_sec_aes_key),
	       "ONRP_SEC_AES_KEY_WORDS too small for ocrypto_aes_ecb_ctx");
_Static_assert(_Alignof(ocrypto_aes_ecb_ctx) <= _Alignof(struct onrp_sec_aes_key),
	       "struct onrp_sec_aes_key under-aligned for ocrypto_aes_ecb_ctx");

static inline ocrypto_aes_ecb_ctx *ctx(const struct onrp_sec_aes_key *k)
{
	return (ocrypto_aes_ecb_ctx *)(uintptr_t)k->w;
}

void onrp_sec_aes_oberon_expand(struct onrp_sec_aes_key *k, const uint8_t key[16])
{
	ocrypto_aes_ecb_init_enc(ctx(k), key, ocrypto_aes128_KEY_BYTES);
}

void onrp_sec_aes_oberon_encrypt(const struct onrp_sec_aes_key *k, const uint8_t in[16],
				 uint8_t out[16])
{
	/* "ct may be same as pt" (ocrypto_aes_ecb.h). */
	ocrypto_aes_ecb_update_enc(ctx(k), out, in, ONRP_SEC_AES_BLOCK);
}
