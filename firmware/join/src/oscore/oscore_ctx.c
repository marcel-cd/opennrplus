// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The OSCORE security context (RFC 8613 3.2): key derivation, nonce,
 * AAD, the OSCORE option, the replay window.
 */

#include <errno.h>
#include <string.h>

#include <onrp/join/cbor.h>

#include "oscore_priv.h"

#define ALG_AES_CCM_16_64_128 10

/* HKDF-Expand(PRK, [id, nil, 10, type, L], L) */
static int derive(const uint8_t prk[ONRP_JOIN_HASH_LEN], const uint8_t *id, size_t id_len,
		  const char *type, size_t out_len, uint8_t *out)
{
	static const uint8_t nil = 0xF6;
	uint8_t info[32];
	struct onrp_cbor_w w;

	onrp_cbor_w_init(&w, info, sizeof(info));
	onrp_cbor_array(&w, 5);
	onrp_cbor_bstr(&w, id, id_len);
	onrp_cbor_raw(&w, &nil, 1); /* no ID Context */
	onrp_cbor_uint(&w, ALG_AES_CCM_16_64_128);
	onrp_cbor_tstr(&w, type, strlen(type));
	onrp_cbor_uint(&w, out_len);

	int n = onrp_cbor_w_done(&w);

	return n < 0 ? n : onrp_join_hkdf_expand(prk, info, (size_t)n, out, out_len);
}

int onrp_oscore_init(struct onrp_oscore *o, const uint8_t *secret, size_t secret_len,
		     const uint8_t *salt, size_t salt_len, const uint8_t *sender_id,
		     size_t sender_id_len, const uint8_t *recipient_id, size_t recipient_id_len)
{
	uint8_t prk[ONRP_JOIN_HASH_LEN];
	const struct onrp_join_part ikm = {secret, secret_len};

	memset(o, 0, sizeof(*o));
	if (sender_id_len > ONRP_OSCORE_ID_MAX || recipient_id_len > ONRP_OSCORE_ID_MAX) {
		return -EINVAL;
	}
	/* An empty ID may come as NULL, which memcpy() does not take even for 0 octets. */
	if (sender_id_len > 0) {
		memcpy(o->sender_id, sender_id, sender_id_len);
	}
	o->sender_id_len = (uint8_t)sender_id_len;
	if (recipient_id_len > 0) {
		memcpy(o->recipient_id, recipient_id, recipient_id_len);
	}
	o->recipient_id_len = (uint8_t)recipient_id_len;

	int err = onrp_join_hmac_sha256(salt, salt_len, &ikm, 1, prk); /* HKDF-Extract */

	if (err == 0) {
		err = derive(prk, sender_id, sender_id_len, "Key", sizeof(o->sender_key),
			     o->sender_key);
	}
	if (err == 0) {
		err = derive(prk, recipient_id, recipient_id_len, "Key", sizeof(o->recipient_key),
			     o->recipient_key);
	}
	if (err == 0) {
		err = derive(prk, NULL, 0, "IV", sizeof(o->common_iv), o->common_iv);
	}
	memset(prk, 0, sizeof(prk));
	if (err) {
		onrp_oscore_wipe(o);
	}
	return err;
}

void oscore_nonce(const struct onrp_oscore *o, const uint8_t *id, size_t id_len,
		  const uint8_t *piv, size_t piv_len, uint8_t nonce[ONRP_JOIN_AEAD_NONCE])
{
	/* size of ID_PIV || ID_PIV padded to 7 || PIV padded to 5, xor Common IV */
	memset(nonce, 0, ONRP_JOIN_AEAD_NONCE);
	nonce[0] = (uint8_t)id_len;
	memcpy(&nonce[1 + ONRP_OSCORE_ID_MAX - id_len], id, id_len);
	memcpy(&nonce[ONRP_JOIN_AEAD_NONCE - piv_len], piv, piv_len);
	for (size_t i = 0; i < ONRP_JOIN_AEAD_NONCE; i++) {
		nonce[i] ^= o->common_iv[i];
	}
}

int oscore_aad(const uint8_t *kid, size_t kid_len, const uint8_t *piv, size_t piv_len,
	       uint8_t *out, size_t cap)
{
	uint8_t ext[2 + 2 + 1 + ONRP_OSCORE_ID_MAX + 1 + ONRP_OSCORE_PIV_MAX + 1];
	struct onrp_cbor_w w;

	onrp_cbor_w_init(&w, ext, sizeof(ext));
	onrp_cbor_array(&w, 5);
	onrp_cbor_uint(&w, 1); /* oscore_version */
	onrp_cbor_array(&w, 1);
	onrp_cbor_uint(&w, ALG_AES_CCM_16_64_128);
	onrp_cbor_bstr(&w, kid, kid_len);
	onrp_cbor_bstr(&w, piv, piv_len);
	onrp_cbor_bstr(&w, NULL, 0); /* no class I options */

	int n = onrp_cbor_w_done(&w);

	if (n < 0) {
		return n;
	}
	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_array(&w, 3);
	onrp_cbor_tstr(&w, "Encrypt0", 8);
	onrp_cbor_bstr(&w, NULL, 0);
	onrp_cbor_bstr(&w, ext, (size_t)n);
	return onrp_cbor_w_done(&w);
}

int oscore_opt_parse(const uint8_t *val, size_t len, const uint8_t **piv, size_t *piv_len,
		     const uint8_t **kid, size_t *kid_len, bool *has_kid)
{
	*piv_len = 0;
	*kid_len = 0;
	*has_kid = false;
	if (len == 0U) {
		return 0; /* all flags zero */
	}

	uint8_t flags = val[0];
	size_t n = flags & 0x07U, pos = 1;

	if ((flags & 0xE0U) != 0U || n > ONRP_OSCORE_PIV_MAX || 1U + n > len) {
		return -EBADMSG;
	}
	if ((flags & 0x10U) != 0U) {
		return -ENOTSUP; /* kid context: not used */
	}
	*piv = &val[pos];
	*piv_len = n;
	pos += n;
	if ((flags & 0x08U) != 0U) {
		if (len - pos > ONRP_OSCORE_ID_MAX) {
			return -EBADMSG;
		}
		*has_kid = true;
		*kid = &val[pos];
		*kid_len = len - pos;
	} else if (pos != len) {
		return -EBADMSG;
	}
	return 0;
}

bool oscore_replay_ok(const struct onrp_oscore *o, uint64_t ssn)
{
	if (!o->rx_any || ssn > o->rx_high) {
		return true;
	}

	uint64_t back = o->rx_high - ssn;

	return back < 32U && (o->rx_window & (1UL << back)) == 0U;
}

void oscore_replay_take(struct onrp_oscore *o, uint64_t ssn)
{
	if (!o->rx_any) {
		o->rx_any = true;
		o->rx_high = ssn;
		o->rx_window = 1U;
	} else if (ssn > o->rx_high) {
		uint64_t shift = ssn - o->rx_high;

		o->rx_window = shift >= 32U ? 1U : (o->rx_window << shift) | 1U;
		o->rx_high = ssn;
	} else {
		o->rx_window |= 1UL << (o->rx_high - ssn);
	}
}

void onrp_oscore_wipe(struct onrp_oscore *o)
{
	memset(o, 0, sizeof(*o));
}
