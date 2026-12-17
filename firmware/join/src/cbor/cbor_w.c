// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The CBOR writer (cbor.h): shortest-form heads, definite lengths. */

#include <errno.h>
#include <string.h>

#include <onrp/join/cbor.h>

void onrp_cbor_w_init(struct onrp_cbor_w *w, uint8_t *buf, size_t cap)
{
	w->buf = buf;
	w->cap = cap;
	w->len = 0;
	w->err = false;
}

static void put(struct onrp_cbor_w *w, const uint8_t *p, size_t n)
{
	if (w->err || n > w->cap - w->len) {
		w->err = true;
		return;
	}
	if (n > 0U) {
		memcpy(&w->buf[w->len], p, n);
	}
	w->len += n;
}

size_t onrp_cbor_head_len(uint64_t n)
{
	return n < 24U ? 1U : n <= 0xFFU ? 2U : n <= 0xFFFFU ? 3U : n <= 0xFFFFFFFFU ? 5U : 9U;
}

static void head(struct onrp_cbor_w *w, uint8_t major, uint64_t v)
{
	uint8_t h[9];
	size_t n = onrp_cbor_head_len(v);
	uint8_t ai = n == 1U ? (uint8_t)v : n == 2U ? 24U : n == 3U ? 25U : n == 5U ? 26U : 27U;

	h[0] = (uint8_t)((major << 5) | ai);
	for (size_t i = 1; i < n; i++) {
		h[i] = (uint8_t)(v >> (8U * (n - 1U - i)));
	}
	put(w, h, n);
}

void onrp_cbor_uint(struct onrp_cbor_w *w, uint64_t v)
{
	head(w, ONRP_CBOR_UINT, v);
}

void onrp_cbor_int(struct onrp_cbor_w *w, int64_t v)
{
	if (v >= 0) {
		head(w, ONRP_CBOR_UINT, (uint64_t)v);
	} else {
		head(w, ONRP_CBOR_NINT, (uint64_t)(-(v + 1)));
	}
}

void onrp_cbor_bstr_head(struct onrp_cbor_w *w, size_t n)
{
	head(w, ONRP_CBOR_BSTR, n);
}

void onrp_cbor_bstr(struct onrp_cbor_w *w, const uint8_t *p, size_t n)
{
	head(w, ONRP_CBOR_BSTR, n);
	put(w, p, n);
}

void onrp_cbor_tstr(struct onrp_cbor_w *w, const char *s, size_t n)
{
	head(w, ONRP_CBOR_TSTR, n);
	put(w, (const uint8_t *)s, n);
}

void onrp_cbor_array(struct onrp_cbor_w *w, size_t n)
{
	head(w, ONRP_CBOR_ARRAY, n);
}

void onrp_cbor_map(struct onrp_cbor_w *w, size_t n)
{
	head(w, ONRP_CBOR_MAP, n);
}

void onrp_cbor_raw(struct onrp_cbor_w *w, const uint8_t *p, size_t n)
{
	put(w, p, n);
}

int onrp_cbor_w_done(const struct onrp_cbor_w *w)
{
	return w->err ? -ENOBUFS : (int)w->len;
}
