// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The test peer's messages (peer.h), on the formulas of peer_keys.h. */

#include <errno.h>
#include <string.h>

#include <onrp/join/cbor.h>
#include <onrp/join/crypto.h>

#include "peer_keys.h"

int peer_msg1(struct peer *p, const uint8_t *suites, size_t suites_len, const uint8_t *ead1,
	      size_t ead1_len, uint8_t *out, size_t cap, size_t *len)
{
	uint8_t y[32];
	struct onrp_cbor_w w;
	int err = onrp_join_p256_public(p->eph, p->g_own, y);

	p->c_i = p->c_own;
	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_uint(&w, 3);
	onrp_cbor_raw(&w, suites, suites_len);
	onrp_cbor_bstr(&w, p->g_own, sizeof(p->g_own));
	onrp_cbor_raw(&w, &p->c_i, 1);
	onrp_cbor_raw(&w, ead1, ead1_len);

	int n = onrp_cbor_w_done(&w);

	if (err || n < 0) {
		return err ? err : n;
	}
	*len = (size_t)n;

	const struct onrp_join_part msg1 = {out, *len};

	return onrp_join_sha256(&msg1, 1, p->th); /* H(message_1), until message_2 */
}

int peer_msg2(struct peer *p, const uint8_t *msg1, size_t msg1_len, const struct peer_ead *ead2,
	      uint8_t *out, size_t cap, size_t *len)
{
	uint8_t y[32], h[HASH], pt[PT_CAP];
	const struct onrp_join_part m1 = {msg1, msg1_len};
	struct onrp_cbor_r r;
	struct onrp_cbor_w w;
	const uint8_t *suites, *g_x;
	uint64_t method;
	size_t n;

	/* message_1 = (METHOD, SUITES_I, G_X, C_I): C_I its last octet */
	onrp_cbor_r_init(&r, msg1, msg1_len);
	if (onrp_cbor_get_uint(&r, &method) != 0 || method != 3U ||
	    onrp_cbor_get_item(&r, &suites, &n) != 0 || onrp_cbor_get_bstr(&r, &g_x, &n) != 0 ||
	    n != 32U || r.pos + 1U != msg1_len) {
		return -EBADMSG;
	}
	memcpy(p->g_other, g_x, 32);
	p->c_i = msg1[r.pos];
	p->c_r = p->c_own;

	int err = onrp_join_p256_public(p->eph, p->g_own, y);

	if (err == 0) {
		err = onrp_join_sha256(&m1, 1, h);
	}
	if (err == 0) {
		err = peer_th_2(p, p->g_own, h);
	}
	if (err == 0) { /* 4.1.1: PRK_3e2m from G_RX, here R with G_X */
		err = peer_prk(p->prk_2e, 1, p->th, p->sk, p->g_other, NULL, p->prk_3e2m);
	}

	int pt_len = err ? err : peer_plaintext(p, 2, p->own, ead2, pt, sizeof(pt));

	if (pt_len < 0) {
		return pt_len;
	}

	/* 5.3.1: message_2 = bstr(G_Y || CIPHERTEXT_2) */
	size_t body = 32U + (size_t)pt_len, head = onrp_cbor_head_len(body);

	if (head + body > cap) {
		return -ENOBUFS;
	}
	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_bstr_head(&w, body);
	memcpy(&out[head], p->g_own, 32);
	err = peer_stream_2(p, pt, (size_t)pt_len, &out[head + 32U]);
	*len = head + body;
	return err ? err : peer_th_next(p, pt, (size_t)pt_len, p->own); /* TH_3 */
}

int peer_msg3(struct peer *p, const uint8_t *msg2, size_t msg2_len, const struct peer_ead *ead3,
	      uint8_t *out, size_t cap, size_t *len)
{
	uint8_t h[HASH], pt[PT_CAP], want[PT_CAP], key[16], iv[13], aad[45];
	struct onrp_cbor_r r;
	struct onrp_cbor_w w;
	const uint8_t *body;
	size_t n;

	onrp_cbor_r_init(&r, msg2, msg2_len);
	if (onrp_cbor_get_bstr(&r, &body, &n) != 0 || !onrp_cbor_r_end(&r) || n <= 32U ||
	    n - 32U > sizeof(pt)) {
		return -EBADMSG;
	}
	memcpy(p->g_other, body, 32);
	memcpy(h, p->th, sizeof(h));
	n -= 32U;

	int err = peer_th_2(p, p->g_other, h);

	if (err == 0) {
		err = peer_stream_2(p, &body[32], n, pt);
	}
	if (err == 0) { /* 4.1.1: PRK_3e2m from G_RX, here X with G_R */
		p->c_r = pt[0];
		err = peer_prk(p->prk_2e, 1, p->th, p->eph, p->other->x, p->other->y, p->prk_3e2m);
	}

	int k = err ? err : peer_plaintext(p, 2, p->other, NULL, want, sizeof(want));

	if (k < 0) {
		return k;
	}
	if ((size_t)k != n || memcmp(pt, want, n) != 0) {
		return -EPERM;
	}
	err = peer_th_next(p, pt, n, p->other); /* TH_3 */
	if (err == 0) { /* 4.1.1: PRK_4e3m from G_IY, here I with G_Y */
		err = peer_prk(p->prk_3e2m, 5, p->th, p->sk, p->g_other, NULL, p->prk_4e3m);
	}
	k = err ? err : peer_plaintext(p, 3, p->own, ead3, pt, sizeof(pt));
	if (k < 0) {
		return k;
	}
	n = (size_t)k;

	/* 5.4.1: message_3 = bstr(CIPHERTEXT_3) */
	size_t head = onrp_cbor_head_len(n + TAG);

	if (head + n + TAG > cap) {
		return -ENOBUFS;
	}
	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_bstr_head(&w, n + TAG);
	err = peer_k_3(p, key, iv, aad);
	if (err == 0) {
		err = onrp_join_aead_encrypt(key, iv, aad, sizeof(aad), pt, n, &out[head]);
	}
	*len = head + n + TAG;
	if (err == 0) {
		err = peer_th_next(p, pt, n, p->own); /* TH_4 */
	}
	return err ? err : peer_prk_out(p);
}

int peer_finish(struct peer *p, const uint8_t *msg3, size_t msg3_len)
{
	uint8_t pt[PT_CAP], want[PT_CAP], key[16], iv[13], aad[45];
	struct onrp_cbor_r r;
	const uint8_t *ct;
	size_t n;

	onrp_cbor_r_init(&r, msg3, msg3_len);
	if (onrp_cbor_get_bstr(&r, &ct, &n) != 0 || !onrp_cbor_r_end(&r) || n <= TAG ||
	    n - TAG > sizeof(pt)) {
		return -EBADMSG;
	}

	int err = peer_k_3(p, key, iv, aad);

	if (err == 0 && onrp_join_aead_decrypt(key, iv, aad, sizeof(aad), ct, n, pt) != 0) {
		return -EPERM;
	}
	n -= TAG;
	if (err == 0) { /* 4.1.1: PRK_4e3m from G_IY, here Y with G_I */
		err = peer_prk(p->prk_3e2m, 5, p->th, p->eph, p->other->x, p->other->y, p->prk_4e3m);
	}

	int k = err ? err : peer_plaintext(p, 3, p->other, NULL, want, sizeof(want));

	if (k < 0) {
		return k;
	}
	if ((size_t)k != n || memcmp(pt, want, n) != 0) {
		return -EPERM;
	}
	err = peer_th_next(p, pt, n, p->other); /* TH_4 */
	return err ? err : peer_prk_out(p);
}

/* 4.2.1, A.1: PRK_exporter = EDHOC_KDF(PRK_out, 10, h'', 32), the Master
 * Secret = EDHOC_KDF(PRK_exporter, 0, h'', 16). */
int peer_oscore_secret(const struct peer *p, uint8_t secret[16])
{
	uint8_t prk[HASH];
	int err = peer_kdf(p->prk_out, 10, NULL, 0, prk, sizeof(prk));

	return err ? err : peer_kdf(prk, 0, NULL, 0, secret, 16);
}
