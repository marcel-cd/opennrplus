// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   smp_cbor.c
 * @brief  The few CBOR items (RFC 8949) of the radio's check: an upload's
 *         request written, MCUboot's answers read (smp_cbor.h).
 */
#include "smp_cbor.h"

#include <string.h>

#define MAJOR_UINT  0u
#define MAJOR_NINT  1u
#define MAJOR_BSTR  2u
#define MAJOR_TSTR  3u
#define MAJOR_ARRAY 4u
#define MAJOR_MAP   5u
#define MAJOR_TAG   6u

#define INDEF     UINT64_MAX /* a map, array or string of indefinite length */
#define DEPTH_MAX 8

/* ---- writing ---------------------------------------------------------- */

/* An item's head, as short as the value allows (as zcbor writes it). */
static size_t put_head(uint8_t *o, uint8_t major, uint32_t v)
{
	uint8_t m = (uint8_t)(major << 5);

	if (v < 24u) {
		o[0] = (uint8_t)(m | v);
		return 1;
	}
	if (v <= 0xffu) {
		o[0] = m | 24u;
		o[1] = (uint8_t)v;
		return 2;
	}
	if (v <= 0xffffu) {
		o[0] = m | 25u;
		o[1] = (uint8_t)(v >> 8);
		o[2] = (uint8_t)v;
		return 3;
	}
	o[0] = m | 26u;
	o[1] = (uint8_t)(v >> 24);
	o[2] = (uint8_t)(v >> 16);
	o[3] = (uint8_t)(v >> 8);
	o[4] = (uint8_t)v;
	return 5;
}

static size_t put_key(uint8_t *o, const char *key)
{
	size_t n = strlen(key);
	size_t h = put_head(o, MAJOR_TSTR, (uint32_t)n);

	memcpy(&o[h], key, n);
	return h + n;
}

size_t smp_cbor_list(uint8_t *out, size_t cap)
{
	if (cap < 1u) return 0;
	out[0] = (uint8_t)(MAJOR_MAP << 5); /* {} */
	return 1;
}

size_t smp_cbor_upload(uint8_t *out, size_t cap, uint32_t off, const uint8_t *data, size_t n,
		       uint32_t total)
{
	/* map, "off" and "len" with values of up to 5 octets, "data" and the
	 * head of its string */
	const size_t most = 1u + 2u * (4u + 5u) + 5u + 5u;
	size_t o = 0;

	if (n > cap || cap - n < most) return 0;
	o += put_head(&out[o], MAJOR_MAP, off == 0 ? 3u : 2u);
	o += put_key(&out[o], "off");
	o += put_head(&out[o], MAJOR_UINT, off);
	if (off == 0) {
		o += put_key(&out[o], "len");
		o += put_head(&out[o], MAJOR_UINT, total);
	}
	o += put_key(&out[o], "data");
	o += put_head(&out[o], MAJOR_BSTR, (uint32_t)n);
	memcpy(&out[o], data, n);
	return o + n;
}

/* ---- reading ---------------------------------------------------------- */

typedef struct {
	const uint8_t *p;
	const uint8_t *end;
} rd_t;

/* An item's head: its major type and argument (INDEF for an indefinite
 * length). */
static bool head(rd_t *r, uint8_t *major, uint64_t *arg)
{
	uint8_t b;
	uint8_t ai;
	size_t n;

	if (r->p >= r->end) return false;
	b = *r->p++;
	ai = b & 0x1fu;
	*major = b >> 5;
	if (ai < 24u) {
		*arg = ai;
		return true;
	}
	if (ai == 31u) {
		*arg = INDEF;
		return *major >= MAJOR_BSTR && *major <= MAJOR_MAP;
	}
	n = ai == 24u ? 1u : ai == 25u ? 2u : ai == 26u ? 4u : ai == 27u ? 8u : 0u;
	if (n == 0 || (size_t)(r->end - r->p) < n) return false;
	*arg = 0;
	while (n-- > 0) *arg = *arg << 8 | *r->p++;
	return true;
}

/* The next entry of a map or an array: *left counts down a definite one;
 * an indefinite one ends at its break (0xFF), which is taken. */
static bool next(rd_t *r, uint64_t *left)
{
	if (*left == INDEF) {
		if (r->p < r->end && *r->p == 0xffu) {
			r->p++;
			return false;
		}
		return true;
	}
	if (*left == 0) return false;
	(*left)--;
	return true;
}

/* Over one item, whatever it holds. */
static bool skip(rd_t *r, int depth)
{
	uint8_t major;
	uint64_t arg;

	if (depth > DEPTH_MAX || !head(r, &major, &arg)) return false;
	switch (major) {
	case MAJOR_BSTR:
	case MAJOR_TSTR:
		if (arg == INDEF) { /* its pieces up to the break */
			uint64_t left = INDEF;

			while (next(r, &left)) {
				if (!skip(r, depth + 1)) return false;
			}
			return true;
		}
		if (arg > (uint64_t)(r->end - r->p)) return false;
		r->p += arg;
		return true;
	case MAJOR_ARRAY:
	case MAJOR_MAP:
		while (next(r, &arg)) {
			if (!skip(r, depth + 1)) return false;
			if (major == MAJOR_MAP && !skip(r, depth + 1)) return false;
		}
		return true;
	case MAJOR_TAG:
		return skip(r, depth + 1);
	default:
		return true; /* an integer, a simple value or a float: its head */
	}
}

static bool read_uint(rd_t *r, uint64_t *v)
{
	uint8_t major;

	return head(r, &major, v) && major == MAJOR_UINT;
}

static bool read_str(rd_t *r, uint8_t want, const uint8_t **s, size_t *n)
{
	uint8_t major;
	uint64_t len;

	if (!head(r, &major, &len) || major != want || len == INDEF ||
	    len > (uint64_t)(r->end - r->p)) {
		return false;
	}
	*s = r->p;
	*n = (size_t)len;
	r->p += len;
	return true;
}

static bool key_is(const uint8_t *k, size_t n, const char *lit)
{
	return n == strlen(lit) && memcmp(k, lit, n) == 0;
}

/* "rc": an integer in int32_t. */
static bool read_rc(rd_t *r, int32_t *rc)
{
	uint8_t major;
	uint64_t v;

	if (!head(r, &major, &v) || v > 0x7fffffffu) return false;
	if (major == MAJOR_UINT) *rc = (int32_t)v;
	else if (major == MAJOR_NINT) *rc = -1 - (int32_t)v;
	else return false;
	return true;
}

/* One entry of "images": {"image"?, "slot", "hash"?, "version", …}. */
static bool read_image(rd_t *r, smp_answer_t *a)
{
	uint8_t major;
	uint64_t left;
	uint64_t image = 0; /* absent in a build with one image */
	uint64_t slot = UINT64_MAX;
	const uint8_t *hash = NULL;
	const uint8_t *ver = NULL;
	size_t hash_n = 0;
	size_t ver_n = 0;

	if (!head(r, &major, &left) || major != MAJOR_MAP) return false;
	while (next(r, &left)) {
		const uint8_t *k;
		size_t kn;
		bool ok;

		if (!read_str(r, MAJOR_TSTR, &k, &kn)) return false;
		if (key_is(k, kn, "image")) ok = read_uint(r, &image);
		else if (key_is(k, kn, "slot")) ok = read_uint(r, &slot);
		else if (key_is(k, kn, "hash")) ok = read_str(r, MAJOR_BSTR, &hash, &hash_n);
		else if (key_is(k, kn, "version")) ok = read_str(r, MAJOR_TSTR, &ver, &ver_n);
		else ok = skip(r, 3); /* "bootable", "confirmed", … */
		if (!ok) return false;
	}
	a->images++;
	if (image != 0 || slot != 0) return true;
	a->slot0 = true;
	if (hash != NULL && hash_n == SMP_HASH_LEN) {
		memcpy(a->hash, hash, SMP_HASH_LEN);
		a->slot0_hash = true;
	}
	if (ver != NULL) {
		size_t n = ver_n < SMP_VERSION_MAX - 1u ? ver_n : SMP_VERSION_MAX - 1u;

		memcpy(a->version, ver, n);
		a->version[n] = '\0';
	}
	return true;
}

int smp_cbor_answer(const uint8_t *b, size_t n, smp_answer_t *a)
{
	rd_t r = {b, b + n};
	uint8_t major;
	uint64_t left;

	memset(a, 0, sizeof(*a));
	if (!head(&r, &major, &left) || major != MAJOR_MAP) return -1;
	while (next(&r, &left)) {
		const uint8_t *k;
		size_t kn;
		uint64_t v = 0;
		bool ok;

		if (!read_str(&r, MAJOR_TSTR, &k, &kn)) return -1;
		if (key_is(k, kn, "rc")) {
			ok = a->has_rc = read_rc(&r, &a->rc);
		} else if (key_is(k, kn, "off")) {
			ok = a->has_off = read_uint(&r, &v) && v <= UINT32_MAX;
			a->off = (uint32_t)v;
		} else if (key_is(k, kn, "images")) {
			uint64_t entries;

			ok = head(&r, &major, &entries) && major == MAJOR_ARRAY;
			while (ok && next(&r, &entries)) ok = read_image(&r, a);
		} else {
			ok = skip(&r, 1);
		}
		if (!ok) return -1;
	}
	return 0;
}
