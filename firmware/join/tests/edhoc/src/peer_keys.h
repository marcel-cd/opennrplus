// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The key schedule of the test peer (peer.h), for peer.c only: the
 * formulas of RFC 9528 4.1, 5.3.2 and 5.4.2 for method 3 and cipher
 * suite 2. `msg` is 2 or 3: the message a MAC or PLAINTEXT belongs to.
 */

#ifndef PEER_KEYS_H_
#define PEER_KEYS_H_

#include "peer.h"

#define HASH   32U
#define MAC    8U
#define TAG    8U
#define PT_CAP 256U /* a PLAINTEXT with its EAD */

/* EDHOC_KDF(PRK, label, context, length). */
int peer_kdf(const uint8_t prk[HASH], uint8_t label, const uint8_t *ctx, size_t ctx_len,
	     uint8_t *out, size_t len);
/* The next PRK: EDHOC_Extract(salt, the shared secret of sk and (x, y)),
 * the salt EDHOC_KDF(prk, label, th, 32). */
int peer_prk(const uint8_t prk[HASH], uint8_t label, const uint8_t th[HASH], const uint8_t *sk,
	     const uint8_t *x, const uint8_t *y, uint8_t out[HASH]);
/* TH_2 from G_Y and H(message_1) into p->th, and PRK_2e. */
int peer_th_2(struct peer *p, const uint8_t *g_y, const uint8_t h_msg1[HASH]);
/* TH_3 / TH_4 from p->th, a PLAINTEXT and its sender's CRED into p->th. */
int peer_th_next(struct peer *p, const uint8_t *pt, size_t pt_len, const struct peer_side *who);
/* PLAINTEXT_2 / PLAINTEXT_3 of `who` with its MAC and `ead` (NULL: none):
 * the length, or a negative errno. */
int peer_plaintext(const struct peer *p, int msg, const struct peer_side *who,
		   const struct peer_ead *ead, uint8_t *pt, size_t cap);
/* PLAINTEXT_2 to CIPHERTEXT_2 or back. */
int peer_stream_2(const struct peer *p, const uint8_t *in, size_t len, uint8_t *out);
/* K_3, IV_3 and the associated data of message_3. */
int peer_k_3(const struct peer *p, uint8_t key[16], uint8_t iv[13], uint8_t aad[45]);
/* PRK_out from PRK_4e3m and TH_4 (p->th). */
int peer_prk_out(struct peer *p);

#endif /* PEER_KEYS_H_ */
