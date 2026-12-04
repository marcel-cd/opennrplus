// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The Parameter Update's body (cojp.h; doc/cloud/cojp.org; plan 5.5, K2):
 * {2: integrity key, 3: cipher key, 15: Key Index}, the keys of the
 * Join Response. */

#include <errno.h>
#include <string.h>

#include <onrp/join/cbor.h>
#include <onrp/join/cojp.h>

#include "cojp_priv.h"

int onrp_cojp_update_encode(const struct onrp_cojp_update *u, uint8_t *out, size_t cap)
{
	struct onrp_cbor_w w;

	if (u->key_index > ONRP_COJP_KEY_INDEX_MAX) {
		return -EINVAL;
	}
	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_map(&w, 3);
	onrp_cbor_uint(&w, K_MAC_INTEGRITY_KEY);
	onrp_cbor_bstr(&w, u->mac_integrity_key, ONRP_COJP_KEY_LEN);
	onrp_cbor_uint(&w, K_MAC_CIPHER_KEY);
	onrp_cbor_bstr(&w, u->mac_cipher_key, ONRP_COJP_KEY_LEN);
	onrp_cbor_uint(&w, K_KEY_INDEX);
	onrp_cbor_uint(&w, u->key_index);
	return onrp_cbor_w_done(&w);
}

int onrp_cojp_update_decode(const uint8_t *in, size_t len, struct onrp_cojp_update *u)
{
	struct onrp_cbor_r r;
	unsigned int seen = 0;
	size_t n;

	memset(u, 0, sizeof(*u));
	onrp_cbor_r_init(&r, in, len);
	if (onrp_cbor_get_map(&r, &n) != 0) {
		return -EBADMSG;
	}
	for (size_t i = 0; i < n; i++) {
		uint64_t k;
		const uint8_t *p;
		size_t pl;
		int err;

		if (onrp_cbor_get_uint(&r, &k) != 0) {
			return -EBADMSG;
		}
		if (k == K_MAC_INTEGRITY_KEY) {
			seen |= 1U;
			err = cojp_get_key(&r, u->mac_integrity_key);
		} else if (k == K_MAC_CIPHER_KEY) {
			seen |= 2U;
			err = cojp_get_key(&r, u->mac_cipher_key);
		} else if (k == K_KEY_INDEX) {
			seen |= 4U;
			err = cojp_get_key_index(&r, &u->key_index);
		} else {
			err = onrp_cbor_get_item(&r, &p, &pl);
		}
		if (err != 0) {
			memset(u, 0, sizeof(*u));
			return -EBADMSG;
		}
	}
	if (seen != 7U) {
		memset(u, 0, sizeof(*u));
		return -EBADMSG;
	}
	return 0;
}
