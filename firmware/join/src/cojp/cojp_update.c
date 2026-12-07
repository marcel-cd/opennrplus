// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The Parameter Update's body (cojp.h; doc/cloud/cojp.org; plan 5.5,
 * 4.5d-3; K2, C1): {2: integrity key, 3: cipher key, 15: Key Index} — the
 * keys of the Join Response —, {16: 1} the switch, {14: {2: MacConfig}}
 * the configuration, each part only when sent. */

#include <errno.h>
#include <string.h>

#include <onrp/join/cbor.h>
#include <onrp/join/cojp.h>

#include "cojp_priv.h"

int onrp_cojp_update_encode(const struct onrp_cojp_update *u, uint8_t *out, size_t cap)
{
	struct onrp_cbor_w w;
	bool index = u->has_keys || u->seal;

	if (u->key_index > ONRP_COJP_KEY_INDEX_MAX || u->mac_cfg_len > ONRP_COJP_MAC_CFG_MAX ||
	    (!index && u->mac_cfg_len == 0U)) {
		return -EINVAL;
	}
	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_map(&w, (u->has_keys ? 2U : 0U) + (index ? 1U : 0U) + (u->seal ? 1U : 0U) +
				  (u->mac_cfg_len > 0U ? 1U : 0U));
	if (u->has_keys) {
		onrp_cbor_uint(&w, K_MAC_INTEGRITY_KEY);
		onrp_cbor_bstr(&w, u->mac_integrity_key, ONRP_COJP_KEY_LEN);
		onrp_cbor_uint(&w, K_MAC_CIPHER_KEY);
		onrp_cbor_bstr(&w, u->mac_cipher_key, ONRP_COJP_KEY_LEN);
	}
	if (u->mac_cfg_len > 0U) {
		onrp_cbor_uint(&w, K_CFG);
		onrp_cbor_map(&w, 1);
		onrp_cbor_uint(&w, KC_MAC_CFG);
		onrp_cbor_bstr(&w, u->mac_cfg, u->mac_cfg_len);
	}
	if (index) {
		onrp_cbor_uint(&w, K_KEY_INDEX);
		onrp_cbor_uint(&w, u->key_index);
	}
	if (u->seal) {
		onrp_cbor_uint(&w, K_SEAL);
		onrp_cbor_uint(&w, 1U);
	}
	return onrp_cbor_w_done(&w);
}

/* The configuration map: its MAC configuration, other keys skipped. */
static int get_cfg(struct onrp_cbor_r *r, struct onrp_cojp_update *u)
{
	size_t n;

	if (onrp_cbor_get_map(r, &n) != 0) {
		return -EBADMSG;
	}
	for (size_t i = 0; i < n; i++) {
		uint64_t k;
		const uint8_t *p;
		size_t pl;

		if (onrp_cbor_get_uint(r, &k) != 0) {
			return -EBADMSG;
		}
		if (k == KC_MAC_CFG) {
			if (onrp_cbor_get_bstr(r, &p, &pl) != 0 || pl == 0U ||
			    pl > ONRP_COJP_MAC_CFG_MAX) {
				return -EBADMSG;
			}
			memcpy(u->mac_cfg, p, pl);
			u->mac_cfg_len = (uint16_t)pl;
		} else if (onrp_cbor_get_item(r, &p, &pl) != 0) {
			return -EBADMSG;
		}
	}
	return 0;
}

static int get_one(struct onrp_cbor_r *r, uint64_t k, struct onrp_cojp_update *u,
		   unsigned int *seen)
{
	const uint8_t *p;
	size_t pl;
	uint64_t v;

	switch (k) {
	case K_MAC_INTEGRITY_KEY:
		*seen |= 1U;
		return cojp_get_key(r, u->mac_integrity_key);
	case K_MAC_CIPHER_KEY:
		*seen |= 2U;
		return cojp_get_key(r, u->mac_cipher_key);
	case K_KEY_INDEX:
		*seen |= 4U;
		return cojp_get_key_index(r, &u->key_index);
	case K_SEAL:
		if (onrp_cbor_get_uint(r, &v) != 0 || v > 1U) {
			return -EBADMSG;
		}
		u->seal = v == 1U;
		return 0;
	case K_CFG:
		return get_cfg(r, u);
	default:
		return onrp_cbor_get_item(r, &p, &pl);
	}
}

int onrp_cojp_update_decode(const uint8_t *in, size_t len, struct onrp_cojp_update *u)
{
	struct onrp_cbor_r r;
	unsigned int seen = 0;
	size_t n;
	bool ok;

	memset(u, 0, sizeof(*u));
	onrp_cbor_r_init(&r, in, len);
	if (onrp_cbor_get_map(&r, &n) != 0) {
		return -EBADMSG;
	}
	for (size_t i = 0; i < n; i++) {
		uint64_t k;

		if (onrp_cbor_get_uint(&r, &k) != 0 || get_one(&r, k, u, &seen) != 0) {
			memset(u, 0, sizeof(*u));
			return -EBADMSG;
		}
	}
	u->has_keys = (seen & 3U) == 3U;
	ok = (seen & 3U) != 1U && (seen & 3U) != 2U &&      /* both halves or none */
	     ((!u->has_keys && !u->seal) || (seen & 4U)) && /* keys and the switch: their index */
	     (u->has_keys || u->seal || u->mac_cfg_len > 0U);
	if (!ok) {
		memset(u, 0, sizeof(*u));
		return -EBADMSG;
	}
	return 0;
}
