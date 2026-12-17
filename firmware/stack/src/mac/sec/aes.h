// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * AES-128 block cipher backends of MAC security mode 1 — internal.
 *
 * Only the forward cipher: CTR and CMAC never decipher a block
 * (TS 103 636-4 cl. 5.9.1). A backend expands a key once and then
 * enciphers single blocks with it; encrypt only reads the key, takes no
 * lock and does not block (interrupt context), and in may equal out.
 *
 *  - portable (aes_soft.c): plain C, always built — the default, the
 *    simulator's and the PC tests', and the reference for the others.
 *  - nrf_oberon (aes_oberon.c, CONFIG_ONRP_MAC_SEC_AES_OBERON): Nordic's
 *    software library on the nRF91, in the application image.
 *
 * onrp_sec_aes_expand() / _encrypt() are the selected one.
 */

#ifndef ONRP_MAC_SEC_AES_H_
#define ONRP_MAC_SEC_AES_H_

#include <stdint.h>

#include <onrp/mac/sec.h>

#define ONRP_SEC_AES_BLOCK 16U

void onrp_sec_aes_soft_expand(struct onrp_sec_aes_key *k, const uint8_t key[16]);
void onrp_sec_aes_soft_encrypt(const struct onrp_sec_aes_key *k, const uint8_t in[16],
			       uint8_t out[16]);

#if defined(CONFIG_ONRP_MAC_SEC_AES_OBERON)
void onrp_sec_aes_oberon_expand(struct onrp_sec_aes_key *k, const uint8_t key[16]);
void onrp_sec_aes_oberon_encrypt(const struct onrp_sec_aes_key *k, const uint8_t in[16],
				 uint8_t out[16]);
#endif

static inline void onrp_sec_aes_expand(struct onrp_sec_aes_key *k, const uint8_t key[16])
{
#if defined(CONFIG_ONRP_MAC_SEC_AES_OBERON)
	onrp_sec_aes_oberon_expand(k, key);
#else
	onrp_sec_aes_soft_expand(k, key);
#endif
}

static inline void onrp_sec_aes_encrypt(const struct onrp_sec_aes_key *k, const uint8_t in[16],
					uint8_t out[16])
{
#if defined(CONFIG_ONRP_MAC_SEC_AES_OBERON)
	onrp_sec_aes_oberon_encrypt(k, in, out);
#else
	onrp_sec_aes_soft_encrypt(k, in, out);
#endif
}

#endif /* ONRP_MAC_SEC_AES_H_ */
