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
/* The largest PLAINTEXT_2 / PLAINTEXT_3, sent or taken: a connection
 * identifier, a credential by value and the MAC. What the peer adds as
 * EAD has to fit into the same octets. */
#define PT_MAX     (ONRP_EDHOC_CID_MAX + 1U + ONRP_EDHOC_CRED_MAX + 4U + MAC_LEN + 1U)
#define IDMAP_MAX  (ONRP_EDHOC_CRED_MAX + 4U)
/* The largest context_2 / context_3: what a PLAINTEXT holds beside the
 * MAC (the EAD with it), ID_CRED as a map (3 octets more than a compact
 * kid), h'TH' and CRED. So every PLAINTEXT that is taken has room. */
#define CTX_MAX    (PT_MAX - (MAC_LEN + 1U) + 3U + 34U + ONRP_EDHOC_CRED_MAX)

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
 * EDHOC_KDF(PRK, label, << [C_R,] ID_CRED, h'TH', CRED, ? EAD >>, 8)
 * (RFC 9528 5.3.2, 5.4.2). ead: the EAD field of the message the MAC is
 * in, as its octets are; none (ead_len 0) in a message made here. */
int edhoc_mac(const uint8_t prk[ONRP_JOIN_HASH_LEN], uint8_t label, const uint8_t *cid,
	      size_t cid_len, const uint8_t *idmap, size_t idmap_len,
	      const uint8_t th[ONRP_JOIN_HASH_LEN], const uint8_t *cred, size_t cred_len,
	      const uint8_t *ead, size_t ead_len, uint8_t mac[MAC_LEN]);

/* K_3 / IV_3 and A_3 = ["Encrypt0", h'', h'TH_3'] for message_3. */
int edhoc_k3(const struct onrp_edhoc *e, uint8_t key[ONRP_JOIN_AEAD_KEY],
	     uint8_t iv[ONRP_JOIN_AEAD_NONCE], uint8_t a3[45]);

/* The EAD field, the rest of a message_1 or PLAINTEXT (RFC 9528 3.8):
 * its octets into *ead / *ead_len (0: none) for the MAC it belongs to.
 * No item is used here. -EBADMSG: an item that is critical, or a field
 * that is not label and value in turn. */
int edhoc_ead(struct onrp_cbor_r *r, const uint8_t **ead, size_t *ead_len);

/* The ephemeral key pair: the given one (tests) or a new one. */
int edhoc_ephemeral(struct onrp_edhoc *e);

bool edhoc_equal(const uint8_t *a, const uint8_t *b, size_t n);
int edhoc_fail(struct onrp_edhoc *e, int err);

#endif /* ONRP_JOIN_EDHOC_PRIV_H_ */
