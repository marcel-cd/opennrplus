// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The test peer's key schedule (peer_keys.h): each function is one
 * formula of RFC 9528, named in its comment. */

#include <errno.h>
#include <string.h>

#include <onrp/join/cbor.h>
#include <onrp/join/crypto.h>

#include "peer_keys.h"

#define CTX_CAP 512U

static const uint8_t BSTR32[2] = {0x58, 0x20}; /* the head of a 32-octet bstr */

/* 4.1.2: EDHOC_KDF(PRK, label, context, length) =
 * HKDF-Expand(PRK, (label, context : bstr, length), length) */
int peer_kdf(const uint8_t prk[HASH], uint8_t label, const uint8_t *ctx, size_t ctx_len,
	     uint8_t *out, size_t len)
{
	uint8_t info[CTX_CAP + 16U];
	struct onrp_cbor_w w;

	onrp_cbor_w_init(&w, info, sizeof(info));
	onrp_cbor_uint(&w, label);
	onrp_cbor_bstr(&w, ctx, ctx_len);
	onrp_cbor_uint(&w, len);

	int n = onrp_cbor_w_done(&w);

	return n < 0 ? n : onrp_join_hkdf_expand(prk, info, (size_t)n, out, len);
}

/* 4.1.1: EDHOC_Extract(salt, IKM) = HKDF-Extract, IKM the shared secret
 * of sk and (x, y). */
static int extract(const uint8_t salt[HASH], const uint8_t *sk, const uint8_t *x,
		   const uint8_t *y, uint8_t out[HASH])
{
	uint8_t secret[32];
	const struct onrp_join_part ikm = {secret, sizeof(secret)};
	int err = onrp_join_p256_ecdh(sk, x, y, secret);

	return err ? err : onrp_join_hmac_sha256(salt, HASH, &ikm, 1, out);
}

/* 4.1.1, 4.1.2: PRK_3e2m = EDHOC_Extract(SALT_3e2m, G_RX) with SALT_3e2m =
 * EDHOC_KDF(PRK_2e, 1, TH_2, 32); PRK_4e3m = EDHOC_Extract(SALT_4e3m, G_IY)
 * with SALT_4e3m = EDHOC_KDF(PRK_3e2m, 5, TH_3, 32). */
int peer_prk(const uint8_t prk[HASH], uint8_t label, const uint8_t th[HASH], const uint8_t *sk,
	     const uint8_t *x, const uint8_t *y, uint8_t out[HASH])
{
	uint8_t salt[HASH];
	int err = peer_kdf(prk, label, th, HASH, salt, sizeof(salt));

	return err ? err : extract(salt, sk, x, y, out);
}

/* 5.3.2: TH_2 = H(G_Y, H(message_1)); 4.1.1: PRK_2e =
 * EDHOC_Extract(TH_2, G_XY). */
int peer_th_2(struct peer *p, const uint8_t *g_y, const uint8_t h_msg1[HASH])
{
	const struct onrp_join_part parts[] = {
		{BSTR32, 2}, {g_y, 32}, {BSTR32, 2}, {h_msg1, HASH}};
	uint8_t th[HASH];
	int err = onrp_join_sha256(parts, 4, th);

	memcpy(p->th, th, sizeof(th));
	return err ? err : extract(p->th, p->eph, p->g_other, NULL, p->prk_2e);
}

/* 5.4.2: TH_3 = H(TH_2, PLAINTEXT_2, CRED_R), TH_4 = H(TH_3, PLAINTEXT_3,
 * CRED_I). */
int peer_th_next(struct peer *p, const uint8_t *pt, size_t pt_len, const struct peer_side *who)
{
	uint8_t th[HASH];
	const struct onrp_join_part parts[] = {
		{BSTR32, 2}, {p->th, HASH}, {pt, pt_len}, {who->cred, who->cred_len}};
	int err = onrp_join_sha256(parts, 4, th);

	memcpy(p->th, th, sizeof(th));
	return err;
}

/* 5.3.2: MAC_2 = EDHOC_KDF(PRK_3e2m, 2, << C_R, ID_CRED_R, TH_2, CRED_R,
 * ? EAD_2 >>, 8); 5.4.2: MAC_3 = EDHOC_KDF(PRK_4e3m, 6, << ID_CRED_I, TH_3,
 * CRED_I, ? EAD_3 >>, 8). */
static int mac(const struct peer *p, int msg, const struct peer_side *who,
	       const struct peer_ead *ead, uint8_t out[MAC])
{
	uint8_t ctx[CTX_CAP];
	struct onrp_cbor_w w;

	onrp_cbor_w_init(&w, ctx, sizeof(ctx));
	if (msg == 2) {
		onrp_cbor_raw(&w, &p->c_r, 1);
	}
	onrp_cbor_raw(&w, who->idmap, who->idmap_len);
	onrp_cbor_bstr(&w, p->th, HASH);
	onrp_cbor_raw(&w, who->cred, who->cred_len);
	if (ead != NULL && !ead->not_in_mac) {
		onrp_cbor_raw(&w, ead->p, ead->len);
	}

	int n = onrp_cbor_w_done(&w);

	if (n < 0) {
		return n;
	}
	return msg == 2 ? peer_kdf(p->prk_3e2m, 2, ctx, (size_t)n, out, MAC)
			: peer_kdf(p->prk_4e3m, 6, ctx, (size_t)n, out, MAC);
}

/* 5.3.2: PLAINTEXT_2 = (C_R, ID_CRED_R, MAC_2, ? EAD_2); 5.4.2:
 * PLAINTEXT_3 = (ID_CRED_I, MAC_3, ? EAD_3). Its length. */
int peer_plaintext(const struct peer *p, int msg, const struct peer_side *who,
		   const struct peer_ead *ead, uint8_t *pt, size_t cap)
{
	uint8_t m[MAC];
	struct onrp_cbor_w w;
	int err = mac(p, msg, who, ead, m);

	onrp_cbor_w_init(&w, pt, cap);
	if (msg == 2) {
		onrp_cbor_raw(&w, &p->c_r, 1);
	}
	onrp_cbor_raw(&w, who->id, who->id_len);
	onrp_cbor_bstr(&w, m, sizeof(m));
	if (ead != NULL) {
		onrp_cbor_raw(&w, ead->p, ead->len);
	}
	return err ? err : onrp_cbor_w_done(&w);
}

/* 5.3.2: CIPHERTEXT_2 = PLAINTEXT_2 XOR KEYSTREAM_2, the same both ways. */
int peer_stream_2(const struct peer *p, const uint8_t *in, size_t len, uint8_t *out)
{
	uint8_t ks[PT_CAP];
	int err = len > sizeof(ks) ? -ENOBUFS : peer_kdf(p->prk_2e, 0, p->th, HASH, ks, len);

	for (size_t i = 0; err == 0 && i < len; i++) {
		out[i] = in[i] ^ ks[i];
	}
	return err;
}

/* 5.4.2, C.3: K_3, IV_3 and the associated data ["Encrypt0", h'', TH_3]. */
int peer_k_3(const struct peer *p, uint8_t key[16], uint8_t iv[13], uint8_t aad[45])
{
	struct onrp_cbor_w w;
	int err = peer_kdf(p->prk_3e2m, 3, p->th, HASH, key, 16);

	if (err == 0) {
		err = peer_kdf(p->prk_3e2m, 4, p->th, HASH, iv, 13);
	}
	onrp_cbor_w_init(&w, aad, 45);
	onrp_cbor_array(&w, 3);
	onrp_cbor_tstr(&w, "Encrypt0", 8);
	onrp_cbor_bstr(&w, NULL, 0);
	onrp_cbor_bstr(&w, p->th, HASH);
	return err ? err : onrp_cbor_w_done(&w) == 45 ? 0 : -ENOBUFS;
}

/* 4.1.3: PRK_out = EDHOC_KDF(PRK_4e3m, 7, TH_4, 32). */
int peer_prk_out(struct peer *p)
{
	return peer_kdf(p->prk_4e3m, 7, p->th, HASH, p->prk_out, sizeof(p->prk_out));
}
