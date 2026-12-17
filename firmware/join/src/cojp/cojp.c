// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* CoJP Join Request / Join Response codec (cojp.h, doc/cloud/cojp.org). */

#include <errno.h>
#include <string.h>

#include <onrp/join/cbor.h>
#include <onrp/join/cojp.h>

#include "cojp_priv.h"

static const char *const status_str[] = {"ok", "pending", "blocked", "unknown_eui64"};

const char *onrp_cojp_status_str(enum onrp_cojp_status s)
{
	return (unsigned int)s < sizeof(status_str) / sizeof(status_str[0]) ? status_str[s] : "?";
}

int onrp_cojp_req_encode(const struct onrp_cojp_req *req, uint8_t *out, size_t cap)
{
	struct onrp_cbor_w w;

	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_map(&w, req->hw_model != 0U ? 1U : 0U);
	if (req->hw_model != 0U) {
		onrp_cbor_uint(&w, KQ_HW_MODEL);
		onrp_cbor_uint(&w, req->hw_model);
	}
	return onrp_cbor_w_done(&w);
}

int onrp_cojp_req_decode(const uint8_t *in, size_t len, struct onrp_cojp_req *req)
{
	struct onrp_cbor_r r;
	size_t n;

	memset(req, 0, sizeof(*req));
	onrp_cbor_r_init(&r, in, len);
	if (onrp_cbor_get_map(&r, &n) != 0) {
		return -EBADMSG;
	}
	for (size_t i = 0; i < n; i++) {
		uint64_t k = 0, v;
		const uint8_t *p;
		size_t pl;
		bool uint_key = onrp_cbor_peek(&r) == ONRP_CBOR_UINT;

		if (uint_key ? onrp_cbor_get_uint(&r, &k) : onrp_cbor_get_item(&r, &p, &pl)) {
			return -EBADMSG;
		}
		if (uint_key && k == KQ_HW_MODEL) {
			if (onrp_cbor_get_uint(&r, &v) != 0 || v > 0xFFFFU) {
				return -EBADMSG;
			}
			req->hw_model = (uint16_t)v;
		} else if (onrp_cbor_get_item(&r, &p, &pl) != 0) { /* the value skipped */
			return -EBADMSG;
		}
	}
	return 0;
}

static size_t reason_len(const char *s)
{
	size_t n = 0;

	while (n < ONRP_COJP_REASON_MAX && s[n] != '\0') {
		n++;
	}
	return n;
}

int onrp_cojp_resp_encode(const struct onrp_cojp_resp *resp, uint8_t *out, size_t cap)
{
	struct onrp_cbor_w w;
	const char *st = onrp_cojp_status_str(resp->status);
	size_t reason = reason_len(resp->reason);
	bool ok = resp->status == ONRP_COJP_OK;
	bool err = resp->status == ONRP_COJP_BLOCKED || resp->status == ONRP_COJP_UNKNOWN;

	if ((unsigned int)resp->status > ONRP_COJP_UNKNOWN) {
		return -EINVAL;
	}
	onrp_cbor_w_init(&w, out, cap);
	/* status, then for ok: the two keys, Network ID, Long RD ID and the optional two */
	onrp_cbor_map(&w, 1U +
				  (ok ? 4U + (resp->issued_at != 0U) + (resp->report_interval_s != 0U) +
						(resp->key_index != 0U)
				      : 0U) +
				  (resp->status == ONRP_COJP_PENDING) + (err && reason > 0U));
	onrp_cbor_uint(&w, K_STATUS);
	onrp_cbor_tstr(&w, st, strlen(st));
	if (ok) {
		onrp_cbor_uint(&w, K_MAC_INTEGRITY_KEY);
		onrp_cbor_bstr(&w, resp->mac_integrity_key, ONRP_COJP_KEY_LEN);
		onrp_cbor_uint(&w, K_MAC_CIPHER_KEY);
		onrp_cbor_bstr(&w, resp->mac_cipher_key, ONRP_COJP_KEY_LEN);
		if (resp->key_index != 0U) { /* absent: 0 */
			onrp_cbor_uint(&w, K_KEY_INDEX);
			onrp_cbor_uint(&w, resp->key_index);
		}
		onrp_cbor_uint(&w, K_NETWORK_ID);
		onrp_cbor_uint(&w, resp->network_id);
		if (resp->issued_at != 0U) {
			onrp_cbor_uint(&w, K_ISSUED_AT);
			onrp_cbor_uint(&w, resp->issued_at);
		}
		onrp_cbor_uint(&w, K_LONG_RD_ID);
		onrp_cbor_uint(&w, resp->long_rd_id);
		if (resp->report_interval_s != 0U) {
			onrp_cbor_uint(&w, K_CFG);
			onrp_cbor_map(&w, 1);
			onrp_cbor_uint(&w, KC_REPORT_INTERVAL_S);
			onrp_cbor_uint(&w, resp->report_interval_s);
		}
	}
	if (resp->status == ONRP_COJP_PENDING) {
		onrp_cbor_uint(&w, K_RETRY_AFTER_S);
		onrp_cbor_uint(&w, resp->retry_after_s);
	}
	if (err && reason > 0U) {
		onrp_cbor_uint(&w, K_REASON);
		onrp_cbor_tstr(&w, resp->reason, reason);
	}
	return onrp_cbor_w_done(&w);
}

static int get_status(struct onrp_cbor_r *r, enum onrp_cojp_status *s)
{
	const char *p;
	size_t n;

	if (onrp_cbor_get_tstr(r, &p, &n) != 0) {
		return -EBADMSG;
	}
	for (unsigned int i = 0; i < sizeof(status_str) / sizeof(status_str[0]); i++) {
		if (strlen(status_str[i]) == n && memcmp(status_str[i], p, n) == 0) {
			*s = (enum onrp_cojp_status)i;
			return 0;
		}
	}
	*s = ONRP_COJP_BLOCKED; /* a status this node does not know: not admitted */
	return 0;
}

int cojp_get_key(struct onrp_cbor_r *r, uint8_t out[ONRP_COJP_KEY_LEN])
{
	const uint8_t *p;
	size_t n;

	if (onrp_cbor_get_bstr(r, &p, &n) != 0 || n != ONRP_COJP_KEY_LEN) {
		return -EBADMSG;
	}
	memcpy(out, p, n);
	return 0;
}

int cojp_get_u32(struct onrp_cbor_r *r, uint32_t *out)
{
	uint64_t v;

	if (onrp_cbor_get_uint(r, &v) != 0 || v > 0xFFFFFFFFU) {
		return -EBADMSG;
	}
	*out = (uint32_t)v;
	return 0;
}

int cojp_get_key_index(struct onrp_cbor_r *r, uint8_t *out)
{
	uint32_t v;

	if (cojp_get_u32(r, &v) != 0 || v > ONRP_COJP_KEY_INDEX_MAX) {
		return -EBADMSG;
	}
	*out = (uint8_t)v;
	return 0;
}

static int get_cfg(struct onrp_cbor_r *r, struct onrp_cojp_resp *resp)
{
	size_t n;
	const uint8_t *p;
	size_t pl;

	if (onrp_cbor_get_map(r, &n) != 0) {
		return -EBADMSG;
	}
	for (size_t i = 0; i < n; i++) {
		uint64_t k;

		if (onrp_cbor_get_uint(r, &k) != 0) {
			return -EBADMSG;
		}
		if (k == KC_REPORT_INTERVAL_S) {
			if (cojp_get_u32(r, &resp->report_interval_s) != 0) {
				return -EBADMSG;
			}
		} else if (onrp_cbor_get_item(r, &p, &pl) != 0) {
			return -EBADMSG;
		}
	}
	return 0;
}

static int get_field(struct onrp_cbor_r *r, uint64_t k, struct onrp_cojp_resp *resp,
		     unsigned int *seen)
{
	const uint8_t *p;
	const char *s;
	size_t n;

	switch (k) {
	case K_STATUS:
		*seen |= 1U;
		return get_status(r, &resp->status);
	case K_MAC_INTEGRITY_KEY:
		*seen |= 2U;
		return cojp_get_key(r, resp->mac_integrity_key);
	case K_MAC_CIPHER_KEY:
		*seen |= 4U;
		return cojp_get_key(r, resp->mac_cipher_key);
	case K_KEY_INDEX:
		return cojp_get_key_index(r, &resp->key_index);
	case K_NETWORK_ID:
		*seen |= 8U;
		return cojp_get_u32(r, &resp->network_id);
	case K_LONG_RD_ID:
		*seen |= 16U;
		return cojp_get_u32(r, &resp->long_rd_id);
	case K_ISSUED_AT:
		return onrp_cbor_get_uint(r, &resp->issued_at);
	case K_RETRY_AFTER_S:
		return cojp_get_u32(r, &resp->retry_after_s);
	case K_CFG:
		return get_cfg(r, resp);
	case K_REASON:
		if (onrp_cbor_get_tstr(r, &s, &n) != 0) {
			return -EBADMSG;
		}
		n = n > ONRP_COJP_REASON_MAX ? ONRP_COJP_REASON_MAX : n;
		memcpy(resp->reason, s, n);
		resp->reason[n] = '\0';
		return 0;
	default:
		return onrp_cbor_get_item(r, &p, &n);
	}
}

int onrp_cojp_resp_decode(const uint8_t *in, size_t len, struct onrp_cojp_resp *resp)
{
	struct onrp_cbor_r r;
	unsigned int seen = 0;
	size_t n;

	memset(resp, 0, sizeof(*resp));
	onrp_cbor_r_init(&r, in, len);
	if (onrp_cbor_get_map(&r, &n) != 0) {
		return -EBADMSG;
	}
	for (size_t i = 0; i < n; i++) {
		uint64_t k;

		if (onrp_cbor_get_uint(&r, &k) != 0 || get_field(&r, k, resp, &seen) != 0) {
			return -EBADMSG;
		}
	}
	if ((seen & 1U) == 0U || (resp->status == ONRP_COJP_OK && seen != 31U)) {
		return -EBADMSG;
	}
	return 0;
}
