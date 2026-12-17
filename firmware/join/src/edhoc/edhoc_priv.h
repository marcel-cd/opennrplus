// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* EDHOC internals shared by edhoc*.c (not an API). */

#ifndef ONRP_JOIN_EDHOC_PRIV_H_
#define ONRP_JOIN_EDHOC_PRIV_H_

#include <onrp/join/cbor.h>
#include <onrp/join/edhoc.h>

enum edhoc_state {
	ST_NEW = 0,
	ST_WAIT_M2, /* Initiator: message_1 sent */
	ST_WAIT_M3, /* Responder: message_2 sent */
	ST_DONE,
	ST_FAILED,
};

#define MAC_LEN    8U
#define PT_MAX     (ONRP_EDHOC_CID_MAX + 1U + ONRP_EDHOC_CRED_MAX + 4U + MAC_LEN + 1U)
#define IDMAP_MAX  (ONRP_EDHOC_CRED_MAX + 4U)
#define CTX_MAX    (ONRP_EDHOC_CID_MAX + 1U + IDMAP_MAX + 34U + ONRP_EDHOC_CRED_MAX)

/* EDHOC_KDF (RFC 9528 4.1.2): Expand(PRK, (label, h'context', length)). */
int edhoc_kdf(const uint8_t prk[ONRP_JOIN_HASH_LEN], uint8_t label, const uint8_t *ctx,
	      size_t ctx_len, uint8_t *out, size_t len);
/* EDHOC_Extract: HMAC-SHA-256 with salt as the key. */
int edhoc_extract(const uint8_t salt[ONRP_JOIN_HASH_LEN], const uint8_t ikm[ONRP_JOIN_P256_LEN],
		  uint8_t out[ONRP_JOIN_HASH_LEN]);
/* TH_3 / TH_4 = H(h'TH', PLAINTEXT, CRED) into e->th. */
int edhoc_th_next(struct onrp_edhoc *e, const uint8_t *pt, size_t pt_len, const uint8_t *cred,
		  size_t cred_len);

/* A connection identifier or a compact kid (RFC 9528 3.3.2): one octet
 * that encodes an int in -24..23 goes as that int, anything else as a
 * byte string. */
void edhoc_cid_write(struct onrp_cbor_w *w, const uint8_t *c, size_t n);
int edhoc_cid_read(struct onrp_cbor_r *r, uint8_t *c, size_t cap, uint8_t *n);

/* Own ID_CRED: the map ({4: kid} or {14: CCS}) for the MAC context,
 * the compact form for the PLAINTEXT. */
int edhoc_own_idmap(const struct onrp_edhoc_cfg *cfg, uint8_t *out, size_t cap);
void edhoc_own_id_plain(struct onrp_cbor_w *w, const struct onrp_edhoc_cfg *cfg);
/* The peer's ID_CRED from its PLAINTEXT: resolved through the callback
 * into e->peer_cred / peer_x / peer_y; its map form into idmap. */
int edhoc_peer_id(struct onrp_edhoc *e, struct onrp_cbor_r *r, uint8_t *idmap, size_t cap,
		  size_t *idmap_len);

/* MAC_2 (label 2, with C_R first) or MAC_3 (label 6, cid NULL):
 * EDHOC_KDF(PRK, label, << [C_R,] ID_CRED, h'TH', CRED >>, 8). */
int edhoc_mac(const uint8_t prk[ONRP_JOIN_HASH_LEN], uint8_t label, const uint8_t *cid,
	      size_t cid_len, const uint8_t *idmap, size_t idmap_len,
	      const uint8_t th[ONRP_JOIN_HASH_LEN], const uint8_t *cred, size_t cred_len,
	      uint8_t mac[MAC_LEN]);

/* K_3 / IV_3 and A_3 = ["Encrypt0", h'', h'TH_3'] for message_3. */
int edhoc_k3(const struct onrp_edhoc *e, uint8_t key[ONRP_JOIN_AEAD_KEY],
	     uint8_t iv[ONRP_JOIN_AEAD_NONCE], uint8_t a3[45]);

/* EAD items after the fields: non-critical skipped, critical -EBADMSG. */
int edhoc_skip_ead(struct onrp_cbor_r *r);

/* The ephemeral key pair: the given one (tests) or a new one. */
int edhoc_ephemeral(struct onrp_edhoc *e);

bool edhoc_equal(const uint8_t *a, const uint8_t *b, size_t n);
int edhoc_fail(struct onrp_edhoc *e, int err);

#endif /* ONRP_JOIN_EDHOC_PRIV_H_ */
