// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* HKDF-Expand (RFC 5869 2.3) with SHA-256 on the backend's HMAC. Plain C. */

#include <errno.h>
#include <string.h>

#include <onrp/join/crypto.h>

int onrp_join_hkdf_expand(const uint8_t prk[ONRP_JOIN_HASH_LEN], const uint8_t *info,
			  size_t info_len, uint8_t *out, size_t out_len)
{
	uint8_t t[ONRP_JOIN_HASH_LEN];
	size_t t_len = 0;
	int err = 0;

	if (out_len > 255U * ONRP_JOIN_HASH_LEN) {
		return -EINVAL;
	}
	for (uint8_t i = 1; err == 0 && out_len > 0U; i++) {
		/* T(i) = HMAC(PRK, T(i-1) | info | i) */
		const struct onrp_join_part parts[] = {{t, t_len}, {info, info_len}, {&i, 1}};
		size_t n = out_len < sizeof(t) ? out_len : sizeof(t);

		err = onrp_join_hmac_sha256(prk, ONRP_JOIN_HASH_LEN, parts, 3, t);
		if (err == 0) {
			memcpy(out, t, n);
			out += n;
			out_len -= n;
			t_len = sizeof(t);
		}
	}
	memset(t, 0, sizeof(t));
	return err;
}
