// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * EDHOC credentials (RFC 9528 3.5): a CCS with a P-256 COSE_Key, named
 * in ID_CRED by 'kid' (label 4) or sent by value (label 14, 'kccs').
 */

#include <errno.h>
#include <string.h>

#include "edhoc_priv.h"

#define ID_KID  4
#define ID_KCCS 14

int onrp_edhoc_ccs_build(const char *subject, const uint8_t *kid, size_t kid_len,
			 const uint8_t x[ONRP_JOIN_P256_LEN], const uint8_t y[ONRP_JOIN_P256_LEN],
			 uint8_t *out, size_t cap)
{
	struct onrp_cbor_w w;

	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_map(&w, 2);
	onrp_cbor_uint(&w, 2); /* sub (RFC 8392) */
	onrp_cbor_tstr(&w, subject, strlen(subject));
	onrp_cbor_uint(&w, 8); /* cnf (RFC 8747) */
	onrp_cbor_map(&w, 1);
	onrp_cbor_uint(&w, 1); /* COSE_Key */
	onrp_cbor_map(&w, 5);
	onrp_cbor_uint(&w, 1); /* kty: EC2 */
	onrp_cbor_uint(&w, 2);
	onrp_cbor_uint(&w, 2); /* kid */
	onrp_cbor_bstr(&w, kid, kid_len);
	onrp_cbor_int(&w, -1); /* crv: P-256 */
	onrp_cbor_uint(&w, 1);
	onrp_cbor_int(&w, -2);
	onrp_cbor_bstr(&w, x, ONRP_JOIN_P256_LEN);
	onrp_cbor_int(&w, -3);
	onrp_cbor_bstr(&w, y, ONRP_JOIN_P256_LEN);
	return onrp_cbor_w_done(&w);
}

/* The COSE_Key map under cnf; r positioned at its first pair. */
static int find_cose_key(struct onrp_cbor_r *r, size_t *pairs)
{
	size_t n, m;
	int64_t label;

	if (onrp_cbor_get_map(r, &n) != 0) {
		return -EBADMSG;
	}
	for (size_t i = 0; i < n; i++) {
		const uint8_t *p;
		size_t len;

		if (onrp_cbor_get_int(r, &label) != 0) {
			return -EBADMSG;
		}
		if (label != 8) {
			if (onrp_cbor_get_item(r, &p, &len) != 0) {
				return -EBADMSG;
			}
			continue;
		}
		if (onrp_cbor_get_map(r, &m) != 0 || m != 1U ||
		    onrp_cbor_get_int(r, &label) != 0 || label != 1) {
			return -EBADMSG;
		}
		return onrp_cbor_get_map(r, pairs);
	}
	return -EBADMSG;
}

int onrp_edhoc_ccs_parse(const uint8_t *ccs, size_t len, uint8_t x[ONRP_JOIN_P256_LEN],
			 uint8_t y[ONRP_JOIN_P256_LEN], const uint8_t **kid, size_t *kid_len)
{
	struct onrp_cbor_r r;
	size_t pairs;
	bool have_x = false, have_y = false, ec2 = false, p256 = false;

	*kid_len = 0;
	onrp_cbor_r_init(&r, ccs, len);
	if (find_cose_key(&r, &pairs) != 0) {
		return -EBADMSG;
	}
	for (size_t i = 0; i < pairs; i++) {
		int64_t label, v;
		const uint8_t *p;
		size_t n;

		if (onrp_cbor_get_int(&r, &label) != 0) {
			return -EBADMSG;
		}
		if (label == 1 || label == -1) {
			if (onrp_cbor_get_int(&r, &v) != 0) {
				return -EBADMSG;
			}
			ec2 |= label == 1 && v == 2;
			p256 |= label == -1 && v == 1;
		} else if (label == 2 || label == -2 || label == -3) {
			if (onrp_cbor_get_bstr(&r, &p, &n) != 0 ||
			    (label != 2 && n != ONRP_JOIN_P256_LEN)) {
				return -EBADMSG;
			}
			if (label == 2) {
				*kid = p;
				*kid_len = n;
			} else {
				memcpy(label == -2 ? x : y, p, ONRP_JOIN_P256_LEN);
				have_x |= label == -2;
				have_y |= label == -3;
			}
		} else if (onrp_cbor_get_item(&r, &p, &n) != 0) {
			return -EBADMSG;
		}
	}
	return (ec2 && p256 && have_x && have_y) ? 0 : -EBADMSG;
}

int onrp_edhoc_fingerprint(const uint8_t x[ONRP_JOIN_P256_LEN], const uint8_t y[ONRP_JOIN_P256_LEN],
			   uint8_t out[ONRP_EDHOC_FINGERPRINT_LEN])
{
	const struct onrp_join_part parts[] = {{x, ONRP_JOIN_P256_LEN}, {y, ONRP_JOIN_P256_LEN}};
	uint8_t h[ONRP_JOIN_HASH_LEN];
	int err = onrp_join_sha256(parts, 2, h);

	memcpy(out, h, ONRP_EDHOC_FINGERPRINT_LEN);
	return err;
}

int edhoc_own_idmap(const struct onrp_edhoc_cfg *cfg, uint8_t *out, size_t cap)
{
	struct onrp_cbor_w w;

	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_map(&w, 1);
	if (cfg->by_value) {
		onrp_cbor_uint(&w, ID_KCCS);
		onrp_cbor_raw(&w, cfg->cred, cfg->cred_len);
	} else {
		onrp_cbor_uint(&w, ID_KID);
		onrp_cbor_bstr(&w, cfg->kid, cfg->kid_len);
	}
	return onrp_cbor_w_done(&w);
}

void edhoc_own_id_plain(struct onrp_cbor_w *w, const struct onrp_edhoc_cfg *cfg)
{
	if (cfg->by_value) {
		onrp_cbor_map(w, 1);
		onrp_cbor_uint(w, ID_KCCS);
		onrp_cbor_raw(w, cfg->cred, cfg->cred_len);
	} else {
		edhoc_cid_write(w, cfg->kid, cfg->kid_len); /* compact kid, RFC 9528 3.5.3.2 */
	}
}

int edhoc_peer_id(struct onrp_edhoc *e, struct onrp_cbor_r *r, uint8_t *idmap, size_t cap,
		  size_t *idmap_len)
{
	struct onrp_edhoc_peer peer = {0};
	uint8_t kid[ONRP_EDHOC_KID_MAX];
	uint8_t kid_n = 0;
	const uint8_t *map_p = NULL;
	size_t map_n = 0;

	if (onrp_cbor_peek(r) == ONRP_CBOR_MAP) {
		struct onrp_cbor_r m;
		size_t pairs;
		int64_t label;

		if (onrp_cbor_get_item(r, &map_p, &map_n) != 0) {
			return -EBADMSG;
		}
		onrp_cbor_r_init(&m, map_p, map_n);
		if (onrp_cbor_get_map(&m, &pairs) != 0 || pairs != 1U ||
		    onrp_cbor_get_int(&m, &label) != 0) {
			return -EBADMSG;
		}
		if (label == ID_KCCS) {
			if (onrp_cbor_get_item(&m, &peer.ccs, &peer.ccs_len) != 0) {
				return -EBADMSG;
			}
		} else if (label != ID_KID ||
			   edhoc_cid_read(&m, kid, sizeof(kid), &kid_n) != 0) {
			return -ENOTSUP; /* x5t, x5chain, ...: not used here */
		}
	} else if (edhoc_cid_read(r, kid, sizeof(kid), &kid_n) != 0) {
		return -EBADMSG;
	}

	if (peer.ccs == NULL) {
		struct onrp_cbor_w w;

		peer.kid = kid;
		peer.kid_len = kid_n;
		onrp_cbor_w_init(&w, idmap, cap); /* {4: h'kid'} */
		onrp_cbor_map(&w, 1);
		onrp_cbor_uint(&w, ID_KID);
		onrp_cbor_bstr(&w, kid, kid_n);

		int n = onrp_cbor_w_done(&w);

		if (n < 0) {
			return -EBADMSG;
		}
		*idmap_len = (size_t)n;
	} else {
		if (map_n > cap) {
			return -EBADMSG;
		}
		memcpy(idmap, map_p, map_n);
		*idmap_len = map_n;
	}

	int err = e->cfg->peer_cred(e->cfg->user, &peer, e->peer_cred, sizeof(e->peer_cred),
				    &e->peer_cred_len);
	const uint8_t *k;
	size_t k_len;

	if (err) {
		return err == -ENOENT ? -EPERM : err;
	}
	return onrp_edhoc_ccs_parse(e->peer_cred, e->peer_cred_len, e->peer_x, e->peer_y, &k,
				    &k_len);
}
