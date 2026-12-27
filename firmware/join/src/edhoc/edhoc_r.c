// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The Responder (the join server): message_1 in, message_2 out, then
 * message_3 in (RFC 9528 5.2.3, 5.3.2, 5.4.3); the run between the two
 * put away and taken back.
 */

#include <errno.h>
#include <string.h>

#include "edhoc_priv.h"

/* METHOD 3, SUITES_I selecting suite 2 (an int, or the last of an
 * array: the more preferred ones before it are not offered here), G_X,
 * C_I, EAD. */
static int parse_msg1(struct onrp_edhoc *e, const uint8_t *msg1, size_t len)
{
	struct onrp_cbor_r r;
	uint64_t method, suite;
	const uint8_t *g_x, *ead;
	size_t n, ead_len;

	onrp_cbor_r_init(&r, msg1, len);
	if (onrp_cbor_get_uint(&r, &method) != 0) {
		return -EBADMSG;
	}
	if (method != ONRP_EDHOC_METHOD) {
		return -ENOTSUP;
	}
	if (onrp_cbor_peek(&r) == ONRP_CBOR_ARRAY) {
		if (onrp_cbor_get_array(&r, &n) != 0 || n < 2U) {
			return -EBADMSG;
		}
		for (size_t i = 0; i < n; i++) {
			if (onrp_cbor_get_uint(&r, &suite) != 0) {
				return -EBADMSG;
			}
		}
	} else if (onrp_cbor_get_uint(&r, &suite) != 0) {
		return -EBADMSG;
	}
	if (suite != ONRP_EDHOC_SUITE) {
		return -ENOTSUP;
	}
	/* EAD_1 is in no MAC: it gets into TH_2 with the whole message_1. */
	if (onrp_cbor_get_bstr(&r, &g_x, &n) != 0 || n != ONRP_JOIN_P256_LEN ||
	    edhoc_cid_read(&r, e->c_peer, sizeof(e->c_peer), &e->c_peer_len) != 0 ||
	    edhoc_ead(&r, &ead, &ead_len) != 0) {
		return -EBADMSG;
	}
	memcpy(e->g_peer, g_x, ONRP_JOIN_P256_LEN);
	return 0;
}

/* TH_2, PRK_2e (G_XY) and PRK_3e2m (G_RX: own static key with G_X). */
static int keys2(struct onrp_edhoc *e, const uint8_t *msg1, size_t len)
{
	static const uint8_t bstr32[2] = {0x58, 0x20};
	uint8_t h1[ONRP_JOIN_HASH_LEN], g[ONRP_JOIN_P256_LEN], salt[ONRP_JOIN_HASH_LEN];
	const struct onrp_join_part m1 = {msg1, len};
	int err = onrp_join_sha256(&m1, 1, h1);

	if (err == 0) {
		err = edhoc_ephemeral(e);
	}
	if (err == 0) {
		const struct onrp_join_part parts[] = {
			{bstr32, 2}, {e->g_own, ONRP_JOIN_P256_LEN}, {bstr32, 2}, {h1, sizeof(h1)}};

		err = onrp_join_sha256(parts, 4, e->th);
	}
	if (err == 0) {
		err = onrp_join_p256_ecdh(e->eph_sk, e->g_peer, NULL, g);
	}
	if (err == 0) {
		err = edhoc_extract(e->th, g, e->prk_2e);
	}
	if (err == 0) {
		err = edhoc_kdf(e->prk_2e, 1, e->th, sizeof(e->th), salt, sizeof(salt));
	}
	if (err == 0) {
		err = onrp_join_p256_ecdh(e->cfg->sk, e->g_peer, NULL, g);
	}
	if (err == 0) {
		err = edhoc_extract(salt, g, e->prk_3e2m);
	}
	memset(g, 0, sizeof(g));
	return err;
}

int onrp_edhoc_msg2(struct onrp_edhoc *e, const uint8_t *msg1, size_t msg1_len, uint8_t *out,
		    size_t cap, size_t *len)
{
	uint8_t idmap[IDMAP_MAX], mac[MAC_LEN], pt[PT_MAX];
	struct onrp_cbor_w w;

	if (e->initiator || e->state != ST_NEW) {
		return -EBADMSG;
	}

	int err = parse_msg1(e, msg1, msg1_len);

	if (err == 0) {
		err = keys2(e, msg1, msg1_len);
	}

	int n = err ? err : edhoc_own_idmap(e->cfg, idmap, sizeof(idmap));

	if (n < 0) {
		return edhoc_fail(e, n);
	}
	err = edhoc_mac(e->prk_3e2m, 2, e->c_own, e->c_own_len, idmap, (size_t)n, e->th,
			e->cfg->cred, e->cfg->cred_len, NULL, 0, mac);

	/* PLAINTEXT_2 = (C_R, ID_CRED_R, MAC_2), no EAD_2 */
	onrp_cbor_w_init(&w, pt, sizeof(pt));
	edhoc_cid_write(&w, e->c_own, e->c_own_len);
	edhoc_own_id_plain(&w, e->cfg);
	onrp_cbor_bstr(&w, mac, sizeof(mac));

	int pt_len = onrp_cbor_w_done(&w);

	if (err == 0 && pt_len < 0) {
		err = pt_len;
	}

	/* message_2 = bstr(G_Y || PLAINTEXT_2 xor KEYSTREAM_2) */
	size_t body = ONRP_JOIN_P256_LEN + (size_t)(pt_len < 0 ? 0 : pt_len);
	size_t head = onrp_cbor_head_len(body);

	if (err == 0 && head + body > cap) {
		err = -ENOBUFS;
	}
	if (err == 0) {
		uint8_t *ct = &out[head + ONRP_JOIN_P256_LEN];

		onrp_cbor_w_init(&w, out, cap);
		onrp_cbor_bstr_head(&w, body);
		memcpy(&out[head], e->g_own, ONRP_JOIN_P256_LEN);
		err = edhoc_kdf(e->prk_2e, 0, e->th, sizeof(e->th), ct, (size_t)pt_len);
		for (int i = 0; err == 0 && i < pt_len; i++) {
			ct[i] ^= pt[i];
		}
		*len = head + body;
	}
	if (err == 0) {
		err = edhoc_th_next(e, pt, (size_t)pt_len, e->cfg->cred, e->cfg->cred_len); /* TH_3 */
	}
	if (err) {
		return edhoc_fail(e, err);
	}
	e->state = ST_WAIT_M3;
	return 0;
}

/* PLAINTEXT_3 = (ID_CRED_I, MAC_3, ? EAD_3): the Initiator's credential,
 * then PRK_4e3m (G_IY: ephemeral Y with its static key) and MAC_3. */
static int check_msg3(struct onrp_edhoc *e, const uint8_t *pt, size_t pt_len)
{
	struct onrp_cbor_r r;
	uint8_t idmap[IDMAP_MAX], mac[MAC_LEN], salt[ONRP_JOIN_HASH_LEN], g[ONRP_JOIN_P256_LEN];
	size_t idmap_len, n, ead_len;
	const uint8_t *mac_rx, *ead;

	onrp_cbor_r_init(&r, pt, pt_len);

	int err = edhoc_peer_id(e, &r, idmap, sizeof(idmap), &idmap_len);

	if (err) {
		return err;
	}
	if (onrp_cbor_get_bstr(&r, &mac_rx, &n) != 0 || n != MAC_LEN ||
	    edhoc_ead(&r, &ead, &ead_len) != 0) {
		return -EBADMSG;
	}
	err = edhoc_kdf(e->prk_3e2m, 5, e->th, sizeof(e->th), salt, sizeof(salt));
	if (err == 0) {
		err = onrp_join_p256_ecdh(e->eph_sk, e->peer_x, e->peer_y, g);
	}
	if (err == 0) {
		err = edhoc_extract(salt, g, e->prk_4e3m);
	}
	if (err == 0) { /* the Initiator's EAD_3 is in its MAC_3 (RFC 9528 5.4.2) */
		err = edhoc_mac(e->prk_4e3m, 6, NULL, 0, idmap, idmap_len, e->th, e->peer_cred,
				e->peer_cred_len, ead, ead_len, mac);
	}
	if (err == 0 && !edhoc_equal(mac, mac_rx, MAC_LEN)) {
		err = -EPERM;
	}
	memset(g, 0, sizeof(g));
	return err;
}

int onrp_edhoc_finish(struct onrp_edhoc *e, const uint8_t *msg3, size_t msg3_len)
{
	uint8_t pt[PT_MAX], key[ONRP_JOIN_AEAD_KEY], iv[ONRP_JOIN_AEAD_NONCE], a3[45];
	struct onrp_cbor_r r;
	const uint8_t *ct;
	size_t ct_len;

	if (e->initiator || e->state != ST_WAIT_M3) {
		return -EBADMSG;
	}
	onrp_cbor_r_init(&r, msg3, msg3_len);
	if (onrp_cbor_get_bstr(&r, &ct, &ct_len) != 0 || !onrp_cbor_r_end(&r) ||
	    ct_len <= ONRP_JOIN_AEAD_TAG || ct_len - ONRP_JOIN_AEAD_TAG > sizeof(pt)) {
		return edhoc_fail(e, -EBADMSG);
	}

	size_t pt_len = ct_len - ONRP_JOIN_AEAD_TAG;
	int err = edhoc_k3(e, key, iv, a3);

	if (err == 0) {
		err = onrp_join_aead_decrypt(key, iv, a3, sizeof(a3), ct, ct_len, pt);
		err = err == -EBADMSG ? -EPERM : err;
	}
	memset(key, 0, sizeof(key));
	if (err == 0) {
		err = check_msg3(e, pt, pt_len);
	}
	if (err == 0) {
		err = edhoc_th_next(e, pt, pt_len, e->peer_cred, e->peer_cred_len); /* TH_4 */
	}
	if (err == 0) {
		err = edhoc_kdf(e->prk_4e3m, 7, e->th, sizeof(e->th), e->prk_out,
				sizeof(e->prk_out));
	}
	if (err) {
		return edhoc_fail(e, err);
	}
	e->state = ST_DONE;
	return 0;
}

int onrp_edhoc_save(const struct onrp_edhoc *e, struct onrp_edhoc_half *h)
{
	if (e->initiator || e->state != ST_WAIT_M3) {
		return -EBADMSG;
	}
	memcpy(h->eph_sk, e->eph_sk, sizeof(h->eph_sk));
	memcpy(h->th, e->th, sizeof(h->th));
	memcpy(h->prk_3e2m, e->prk_3e2m, sizeof(h->prk_3e2m));
	memcpy(h->c_own, e->c_own, sizeof(h->c_own));
	h->c_own_len = e->c_own_len;
	memcpy(h->c_peer, e->c_peer, sizeof(h->c_peer));
	h->c_peer_len = e->c_peer_len;
	return 0;
}

int onrp_edhoc_load(struct onrp_edhoc *e, const struct onrp_edhoc_cfg *cfg,
		    const struct onrp_edhoc_half *h)
{
	int err = onrp_edhoc_init(e, false, cfg, h->c_own, h->c_own_len);

	if (err) {
		return err;
	}
	memcpy(e->eph_sk, h->eph_sk, sizeof(h->eph_sk));
	memcpy(e->th, h->th, sizeof(h->th));
	memcpy(e->prk_3e2m, h->prk_3e2m, sizeof(h->prk_3e2m));
	memcpy(e->c_peer, h->c_peer, sizeof(h->c_peer));
	e->c_peer_len = h->c_peer_len;
	e->state = ST_WAIT_M3;
	return 0;
}
