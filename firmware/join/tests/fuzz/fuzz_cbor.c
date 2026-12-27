// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the CBOR reader (src/cbor/cbor_r.c): the input is read
 * as a sequence of items, each with every reading function.
 *
 * What must hold: a function that refuses leaves the position where it
 * was; one that takes an item stays inside the input; the functions agree
 * on what the item is; a value written again (cbor_w.c) reads back the
 * same, and gives the same octets when the input had the shortest form.
 */

#include <string.h>

#include <onrp/join/cbor.h>

#include "fuzz_common.h"

static const uint8_t *in;
static size_t in_len;

/* A reading function called on a copy of the reader r0: true if it took
 * an item, and *stop where it then stands. */
#define TRY(call, r0, stop)                                                                      \
	({                                                                                       \
		struct onrp_cbor_r c = *(r0);                                                    \
		int e = call;                                                                    \
		FUZZ_CHECK(e == 0 ? c.pos > (r0)->pos && c.pos <= in_len : c.pos == (r0)->pos);  \
		*(stop) = c.pos;                                                                 \
		e == 0;                                                                          \
	})

/* v written by the writer and read again; the same octets as the input's
 * when those were not longer. */
static void again_int(const struct onrp_cbor_r *r, size_t used, int64_t v, bool is_uint,
		      uint64_t u)
{
	uint8_t buf[9];
	struct onrp_cbor_w w;
	struct onrp_cbor_r back;
	int64_t v2 = 0;
	uint64_t u2 = 0;
	int n;

	onrp_cbor_w_init(&w, buf, sizeof(buf));
	if (is_uint) {
		onrp_cbor_uint(&w, u);
	} else {
		onrp_cbor_int(&w, v);
	}
	n = onrp_cbor_w_done(&w);
	FUZZ_CHECK(n > 0 && (size_t)n <= used);
	FUZZ_CHECK((size_t)n < used || memcmp(buf, &in[r->pos], used) == 0);
	onrp_cbor_r_init(&back, buf, (size_t)n);
	if (is_uint) {
		FUZZ_CHECK(onrp_cbor_get_uint(&back, &u2) == 0 && u2 == u);
	} else {
		FUZZ_CHECK(onrp_cbor_get_int(&back, &v2) == 0 && v2 == v);
	}
	FUZZ_CHECK(onrp_cbor_r_end(&back));
}

/* A whole item (get_item) read once more on its own: the same length. */
static void again_item(const uint8_t *p, size_t n)
{
	struct onrp_cbor_r r;
	const uint8_t *q;
	size_t m;

	FUZZ_CHECK(fuzz_inside(p, n, in, in_len) && n > 0U);
	onrp_cbor_r_init(&r, p, n);
	FUZZ_CHECK(onrp_cbor_get_item(&r, &q, &m) == 0 && q == p && m == n);
	FUZZ_CHECK(onrp_cbor_r_end(&r));
}

/* One item at r with every function; r moves past its head (an array, a
 * map: their elements come next) or past the item. false: no item here. */
static bool step(struct onrp_cbor_r *r)
{
	int major = onrp_cbor_peek(r);
	const uint8_t *p = NULL, *item = NULL;
	const char *s = NULL;
	size_t n = 0, nt = 0, count = 0, pairs = 0, item_len = 0;
	size_t end, end_u, end_i, end_b, end_t, end_a, end_m;
	uint64_t u = 0;
	int64_t v = 0;
	bool whole = TRY(onrp_cbor_get_item(&c, &item, &item_len), r, &end);
	bool is_u = TRY(onrp_cbor_get_uint(&c, &u), r, &end_u);
	bool is_i = TRY(onrp_cbor_get_int(&c, &v), r, &end_i);
	bool is_b = TRY(onrp_cbor_get_bstr(&c, &p, &n), r, &end_b);
	bool is_t = TRY(onrp_cbor_get_tstr(&c, &s, &nt), r, &end_t);
	bool is_a = TRY(onrp_cbor_get_array(&c, &count), r, &end_a);
	bool is_m = TRY(onrp_cbor_get_map(&c, &pairs), r, &end_m);

	FUZZ_CHECK(major >= 0 && major <= 7);
	FUZZ_CHECK((is_u || is_i) + is_b + is_t + is_a + is_m <= 1);
	FUZZ_CHECK(!is_u || major == ONRP_CBOR_UINT);
	FUZZ_CHECK(!is_i || major == (v < 0 ? ONRP_CBOR_NINT : ONRP_CBOR_UINT));
	FUZZ_CHECK(!is_b || major == ONRP_CBOR_BSTR);
	FUZZ_CHECK(!is_t || major == ONRP_CBOR_TSTR);
	FUZZ_CHECK(!is_a || major == ONRP_CBOR_ARRAY);
	FUZZ_CHECK(!is_m || major == ONRP_CBOR_MAP);
	if (whole) {
		FUZZ_CHECK(item == &in[r->pos] && item_len == end - r->pos);
		again_item(item, item_len);
	}
	if (is_u || is_i) {
		size_t stop = is_u ? end_u : end_i;

		FUZZ_CHECK(whole && stop == end);
		FUZZ_CHECK(!(is_u && is_i) || (end_u == end_i && v >= 0 && (uint64_t)v == u));
		again_int(r, stop - r->pos, v, is_u, u);
		r->pos = stop;
	} else if (is_b || is_t) {
		const uint8_t *q = is_b ? p : (const uint8_t *)s;

		n = is_b ? n : nt;
		FUZZ_CHECK(whole && (is_b ? end_b : end_t) == end);
		FUZZ_CHECK(fuzz_inside(q, n, in, in_len) && q + n == &in[end]);
		r->pos = end;
	} else if (is_a || is_m) {
		r->pos = is_a ? end_a : end_m;
		FUZZ_CHECK((is_a ? count : pairs) <= in_len && (!whole || r->pos <= end));
	} else if (whole) {
		/* only a negative integer below int64_t has no function of its own */
		FUZZ_CHECK(major == ONRP_CBOR_NINT);
		r->pos = end;
	} else {
		return false;
	}
	return true;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct onrp_cbor_r r;

	in = data;
	in_len = size;
	onrp_cbor_r_init(&r, data, size);
	while (!onrp_cbor_r_end(&r) && step(&r)) {
	}
	FUZZ_CHECK(r.pos <= size);
	FUZZ_CHECK(!onrp_cbor_r_end(&r) || onrp_cbor_peek(&r) < 0);
	return 0;
}

static void seeds(void)
{
	/* {1: "ok", 2: h'1111', 14: {1: 300}, 4: 0x12345678}: as a Join Response */
	static const uint8_t map[] = {0xA4, 0x01, 0x62, 'o',  'k',  0x02, 0x42, 0x11, 0x11, 0x0E,
				      0xA1, 0x01, 0x19, 0x01, 0x2C, 0x04, 0x1A, 0x12, 0x34, 0x56,
				      0x78};
	/* 3, [6, 2], h'8af6f430', -14, 0: a sequence as message_1 is one */
	static const uint8_t sequence[] = {0x03, 0x82, 0x06, 0x02, 0x44, 0x8A,
					   0xF6, 0xF4, 0x30, 0x2D, 0x00};
	/* [[[[[1]]]], -1, 2^64 - 1, -2^63, 24 written long]: deeper than an item
	 * may be nested, and the ends of the integers */
	static const uint8_t ends[] = {0x85, 0x81, 0x81, 0x81, 0x81, 0x01, 0x20, 0x1B, 0xFF, 0xFF,
				       0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x3B, 0x7F, 0xFF, 0xFF,
				       0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x19, 0x00, 0x18};

	fuzz_seed("map", map, sizeof(map));
	fuzz_seed("sequence", sequence, sizeof(sequence));
	fuzz_seed("ends", ends, sizeof(ends));
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	fuzz_seeds(seeds);
	return 0;
}
