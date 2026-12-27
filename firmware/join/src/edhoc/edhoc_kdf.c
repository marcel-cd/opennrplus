// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * EDHOC key schedule pieces (RFC 9528 4.1): EDHOC_KDF, Extract, the
 * transcript hashes, MAC_2 / MAC_3, K_3 / IV_3 / A_3, plus the small
 * helpers every message uses.
 */

#include <errno.h>
#include <string.h>

#include "edhoc_priv.h"

int edhoc_kdf(const uint8_t prk[ONRP_JOIN_HASH_LEN], uint8_t label, const uint8_t *ctx,
	      size_t ctx_len, uint8_t *out, size_t len)
{
	uint8_t info[CTX_MAX + 16];
	struct onrp_cbor_w w;

	onrp_cbor_w_init(&w, info, sizeof(info));
	onrp_cbor_uint(&w, label);
	onrp_cbor_bstr(&w, ctx, ctx_len);
	onrp_cbor_uint(&w, len);

	int n = onrp_cbor_w_done(&w);

	return n < 0 ? n : onrp_join_hkdf_expand(prk, info, (size_t)n, out, len);
}

int edhoc_extract(const uint8_t salt[ONRP_JOIN_HASH_LEN], const uint8_t ikm[ONRP_JOIN_P256_LEN],
		  uint8_t out[ONRP_JOIN_HASH_LEN])
{
	const struct onrp_join_part part = {ikm, ONRP_JOIN_P256_LEN};

	return onrp_join_hmac_sha256(salt, ONRP_JOIN_HASH_LEN, &part, 1, out);
}

static const uint8_t BSTR32[2] = {0x58, 0x20}; /* the head of a 32-octet bstr */

int edhoc_th_next(struct onrp_edhoc *e, const uint8_t *pt, size_t pt_len, const uint8_t *cred,
		  size_t cred_len)
{
	const struct onrp_join_part parts[] = {
		{BSTR32, sizeof(BSTR32)}, {e->th, sizeof(e->th)}, {pt, pt_len}, {cred, cred_len}};

	return onrp_join_sha256(parts, 4, e->th);
}

void edhoc_cid_write(struct onrp_cbor_w *w, const uint8_t *c, size_t n)
{
	if (n == 1U && (c[0] <= 0x17U || (c[0] >= 0x20U && c[0] <= 0x37U))) {
		onrp_cbor_raw(w, c, 1);
	} else {
		onrp_cbor_bstr(w, c, n);
	}
}

int edhoc_cid_read(struct onrp_cbor_r *r, uint8_t *c, size_t cap, uint8_t *n)
{
	int major = onrp_cbor_peek(r);

	if (major == ONRP_CBOR_UINT || major == ONRP_CBOR_NINT) {
		int64_t v;
		size_t at = r->pos;

		/* One octet: an int in -24..23 in its only form. The same value
		 * with a longer head is no identifier (RFC 9528 3.3.2). */
		if (onrp_cbor_get_int(r, &v) != 0 || r->pos != at + 1U || cap < 1U) {
			r->pos = at;
			return -EBADMSG;
		}
		c[0] = r->p[at];
		*n = 1;
		return 0;
	}

	const uint8_t *p;
	size_t len;

	if (onrp_cbor_get_bstr(r, &p, &len) != 0 || len == 0U || len > cap) {
		return -EBADMSG;
	}
	memcpy(c, p, len);
	*n = (uint8_t)len;
	return 0;
}

int edhoc_mac(const uint8_t prk[ONRP_JOIN_HASH_LEN], uint8_t label, const uint8_t *cid,
	      size_t cid_len, const uint8_t *idmap, size_t idmap_len,
	      const uint8_t th[ONRP_JOIN_HASH_LEN], const uint8_t *cred, size_t cred_len,
	      const uint8_t *ead, size_t ead_len, uint8_t mac[MAC_LEN])
{
	uint8_t ctx[CTX_MAX];
	struct onrp_cbor_w w;

	onrp_cbor_w_init(&w, ctx, sizeof(ctx));
	if (cid != NULL) {
		edhoc_cid_write(&w, cid, cid_len);
	}
	onrp_cbor_raw(&w, idmap, idmap_len);
	onrp_cbor_bstr(&w, th, ONRP_JOIN_HASH_LEN);
	onrp_cbor_raw(&w, cred, cred_len);
	onrp_cbor_raw(&w, ead, ead_len); /* ? EAD_2 / ? EAD_3: the context's last part */

	int n = onrp_cbor_w_done(&w);

	return n < 0 ? n : edhoc_kdf(prk, label, ctx, (size_t)n, mac, MAC_LEN);
}

int edhoc_k3(const struct onrp_edhoc *e, uint8_t key[ONRP_JOIN_AEAD_KEY],
	     uint8_t iv[ONRP_JOIN_AEAD_NONCE], uint8_t a3[45])
{
	static const uint8_t head[] = {0x83, 0x68, 'E', 'n', 'c', 'r', 'y', 'p', 't', '0', 0x40,
				       0x58, 0x20};
	int err = edhoc_kdf(e->prk_3e2m, 3, e->th, sizeof(e->th), key, ONRP_JOIN_AEAD_KEY);

	if (err == 0) {
		err = edhoc_kdf(e->prk_3e2m, 4, e->th, sizeof(e->th), iv, ONRP_JOIN_AEAD_NONCE);
	}
	memcpy(a3, head, sizeof(head));
	memcpy(&a3[sizeof(head)], e->th, sizeof(e->th));
	return err;
}

/*
 * EAD_x = 1* ( ead_label : int, ? ead_value : bstr ) (RFC 9528 3.8). No
 * label means anything to this side, so an item with a negative label
 * (critical) ends the run and every other one, padding (label 0, 3.8.1)
 * among them, is left unread. Left unread is not left out: the field
 * stays part of the message, in the transcript hash through message_1 or
 * the PLAINTEXT and in MAC_2 / MAC_3 through their context.
 */
int edhoc_ead(struct onrp_cbor_r *r, const uint8_t **ead, size_t *ead_len)
{
	size_t start = r->pos;

	while (!onrp_cbor_r_end(r)) {
		int64_t label;
		const uint8_t *value;
		size_t n;

		if (onrp_cbor_get_int(r, &label) != 0 || label < 0) {
			return -EBADMSG; /* no label, or critical and not understood */
		}
		if (onrp_cbor_peek(r) == ONRP_CBOR_BSTR && onrp_cbor_get_bstr(r, &value, &n) != 0) {
			return -EBADMSG;
		}
	}
	*ead = &r->p[start];
	*ead_len = r->pos - start;
	return 0;
}

int edhoc_ephemeral(struct onrp_edhoc *e)
{
	uint8_t y[ONRP_JOIN_P256_LEN];

	if (e->eph_given) {
		return onrp_join_p256_public(e->eph_sk, e->g_own, y);
	}
	return onrp_join_p256_keygen(e->eph_sk, e->g_own, y);
}

bool edhoc_equal(const uint8_t *a, const uint8_t *b, size_t n)
{
	uint8_t d = 0;

	for (size_t i = 0; i < n; i++) {
		d |= a[i] ^ b[i];
	}
	return d == 0U;
}

int edhoc_fail(struct onrp_edhoc *e, int err)
{
	onrp_edhoc_wipe(e);
	e->state = ST_FAILED;
	return err;
}
