// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The Initiator (the node): message_1, then message_2 in and message_3
 * out (RFC 9528 5.2, 5.3.3, 5.4.2).
 */

#include <errno.h>
#include <string.h>

#include "edhoc_priv.h"

int onrp_edhoc_msg1(struct onrp_edhoc *e, uint8_t *out, size_t cap, size_t *len)
{
	static const uint8_t suite2 = ONRP_EDHOC_SUITE;
	struct onrp_cbor_w w;

	if (!e->initiator || e->state != ST_NEW) {
		return -EBADMSG;
	}

	int err = edhoc_ephemeral(e);

	if (err) {
		return edhoc_fail(e, err);
	}
	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_uint(&w, ONRP_EDHOC_METHOD);
	if (e->suites_i != NULL) {
		onrp_cbor_raw(&w, e->suites_i, e->suites_len);
	} else {
		onrp_cbor_raw(&w, &suite2, 1);
	}
	onrp_cbor_bstr(&w, e->g_own, sizeof(e->g_own));
	edhoc_cid_write(&w, e->c_own, e->c_own_len);

	int n = onrp_cbor_w_done(&w);

	if (n < 0) {
		return edhoc_fail(e, n);
	}
	*len = (size_t)n;

	/* TH_2 needs H(message_1); kept in th until then. */
	const struct onrp_join_part part = {out, *len};

	err = onrp_join_sha256(&part, 1, e->th);
	if (err) {
		return edhoc_fail(e, err);
	}
	e->state = ST_WAIT_M2;
	return 0;
}

/* message_2 = bstr(G_Y || CIPHERTEXT_2): G_Y, PRK_2e, PLAINTEXT_2. */
static int open_msg2(struct onrp_edhoc *e, const uint8_t *msg2, size_t msg2_len, uint8_t *pt,
		     size_t *pt_len)
{
	static const uint8_t bstr32[2] = {0x58, 0x20};
	struct onrp_cbor_r r;
	const uint8_t *p;
	size_t n;
	uint8_t g_xy[ONRP_JOIN_P256_LEN];

	onrp_cbor_r_init(&r, msg2, msg2_len);
	if (onrp_cbor_get_bstr(&r, &p, &n) != 0 || !onrp_cbor_r_end(&r) ||
	    n <= ONRP_JOIN_P256_LEN || n - ONRP_JOIN_P256_LEN > PT_MAX) {
		return -EBADMSG;
	}
	memcpy(e->g_peer, p, ONRP_JOIN_P256_LEN);
	*pt_len = n - ONRP_JOIN_P256_LEN;

	/* TH_2 = H(G_Y, H(message_1)) */
	const struct onrp_join_part parts[] = {{bstr32, 2}, {e->g_peer, ONRP_JOIN_P256_LEN},
					       {bstr32, 2}, {e->th, ONRP_JOIN_HASH_LEN}};
	int err = onrp_join_sha256(parts, 4, e->th);

	if (err == 0) {
		err = onrp_join_p256_ecdh(e->eph_sk, e->g_peer, NULL, g_xy);
	}
	if (err == 0) {
		err = edhoc_extract(e->th, g_xy, e->prk_2e);
	}
	if (err == 0) {
		err = edhoc_kdf(e->prk_2e, 0, e->th, sizeof(e->th), pt, *pt_len); /* KEYSTREAM_2 */
	}
	for (size_t i = 0; err == 0 && i < *pt_len; i++) {
		pt[i] ^= p[ONRP_JOIN_P256_LEN + i];
	}
	memset(g_xy, 0, sizeof(g_xy));
	return err;
}

/* PRK_3e2m from G_RX: the ephemeral X with the Responder's static key. */
static int prk_3e2m(struct onrp_edhoc *e)
{
	uint8_t salt[ONRP_JOIN_HASH_LEN], g_rx[ONRP_JOIN_P256_LEN];
	int err = edhoc_kdf(e->prk_2e, 1, e->th, sizeof(e->th), salt, sizeof(salt));

	if (err == 0) {
		err = onrp_join_p256_ecdh(e->eph_sk, e->peer_x, e->peer_y, g_rx);
	}
	if (err == 0) {
		err = edhoc_extract(salt, g_rx, e->prk_3e2m);
	}
	memset(g_rx, 0, sizeof(g_rx));
	return err;
}

/* PRK_4e3m from G_IY: the own static key with the ephemeral Y. */
static int prk_4e3m(struct onrp_edhoc *e)
{
	uint8_t salt[ONRP_JOIN_HASH_LEN], g_iy[ONRP_JOIN_P256_LEN];
	int err = edhoc_kdf(e->prk_3e2m, 5, e->th, sizeof(e->th), salt, sizeof(salt));

	if (err == 0) {
		err = onrp_join_p256_ecdh(e->cfg->sk, e->g_peer, NULL, g_iy);
	}
	if (err == 0) {
		err = edhoc_extract(salt, g_iy, e->prk_4e3m);
	}
	memset(g_iy, 0, sizeof(g_iy));
	return err;
}

static int check_msg2(struct onrp_edhoc *e, const uint8_t *pt, size_t pt_len)
{
	struct onrp_cbor_r r;
	uint8_t idmap[IDMAP_MAX], mac[MAC_LEN];
	size_t idmap_len, n, ead_len;
	const uint8_t *mac_rx, *ead;

	onrp_cbor_r_init(&r, pt, pt_len);
	if (edhoc_cid_read(&r, e->c_peer, sizeof(e->c_peer), &e->c_peer_len) != 0) {
		return -EBADMSG;
	}

	int err = edhoc_peer_id(e, &r, idmap, sizeof(idmap), &idmap_len);

	if (err) {
		return err;
	}
	if (onrp_cbor_get_bstr(&r, &mac_rx, &n) != 0 || n != MAC_LEN ||
	    edhoc_ead(&r, &ead, &ead_len) != 0) {
		return -EBADMSG;
	}
	err = prk_3e2m(e);
	if (err == 0) { /* the Responder's EAD_2 is in its MAC_2 (RFC 9528 5.3.2) */
		err = edhoc_mac(e->prk_3e2m, 2, e->c_peer, e->c_peer_len, idmap, idmap_len, e->th,
				e->peer_cred, e->peer_cred_len, ead, ead_len, mac);
	}
	if (err == 0 && !edhoc_equal(mac, mac_rx, MAC_LEN)) {
		err = -EPERM;
	}
	return err;
}

/* PLAINTEXT_3 = (ID_CRED_I, MAC_3), no EAD_3; its CIPHERTEXT_3 as
 * message_3. */
static int seal_msg3(struct onrp_edhoc *e, uint8_t *out, size_t cap, size_t *len)
{
	uint8_t idmap[IDMAP_MAX], mac[MAC_LEN], pt[PT_MAX], key[ONRP_JOIN_AEAD_KEY],
		iv[ONRP_JOIN_AEAD_NONCE], a3[45];
	struct onrp_cbor_w w;
	int n = edhoc_own_idmap(e->cfg, idmap, sizeof(idmap));
	int err = n < 0 ? n : 0;

	if (err == 0) {
		err = edhoc_mac(e->prk_4e3m, 6, NULL, 0, idmap, (size_t)n, e->th, e->cfg->cred,
				e->cfg->cred_len, NULL, 0, mac);
	}
	onrp_cbor_w_init(&w, pt, sizeof(pt));
	edhoc_own_id_plain(&w, e->cfg);
	onrp_cbor_bstr(&w, mac, sizeof(mac));

	int pt_len = onrp_cbor_w_done(&w);

	if (err == 0 && pt_len < 0) {
		err = pt_len;
	}
	if (err == 0) {
		err = edhoc_k3(e, key, iv, a3);
	}
	if (err == 0) {
		size_t ct_len = (size_t)pt_len + ONRP_JOIN_AEAD_TAG;
		size_t head = onrp_cbor_head_len(ct_len);

		if (head + ct_len > cap) {
			err = -ENOBUFS;
		} else {
			onrp_cbor_w_init(&w, out, cap);
			onrp_cbor_bstr_head(&w, ct_len);
			err = onrp_join_aead_encrypt(key, iv, a3, sizeof(a3), pt, (size_t)pt_len,
						     &out[head]);
			*len = head + ct_len;
		}
	}
	if (err == 0) {
		err = edhoc_th_next(e, pt, (size_t)pt_len, e->cfg->cred, e->cfg->cred_len);
	}
	memset(key, 0, sizeof(key));
	return err;
}

int onrp_edhoc_msg3(struct onrp_edhoc *e, const uint8_t *msg2, size_t msg2_len, uint8_t *out,
		    size_t cap, size_t *len)
{
	uint8_t pt[PT_MAX];
	size_t pt_len;

	if (!e->initiator || e->state != ST_WAIT_M2) {
		return -EBADMSG;
	}

	int err = open_msg2(e, msg2, msg2_len, pt, &pt_len);

	if (err == 0) {
		err = check_msg2(e, pt, pt_len);
	}
	if (err == 0) {
		err = edhoc_th_next(e, pt, pt_len, e->peer_cred, e->peer_cred_len); /* TH_3 */
	}
	if (err == 0) {
		err = prk_4e3m(e);
	}
	if (err == 0) {
		err = seal_msg3(e, out, cap, len); /* also TH_4 */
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
