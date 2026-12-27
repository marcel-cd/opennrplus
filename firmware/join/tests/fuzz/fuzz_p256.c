// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for onrp_join_p256_y() (src/crypto/p256.c): the x of an
 * ephemeral key, as message_1 and message_2 carry it, of which the
 * library works out a y before the key goes to the crypto backend.
 *
 * What must hold, checked here with plain long arithmetic of its own
 * (bit by bit, no Montgomery form): a y that is given is on the curve,
 * y^2 = x^3 - 3x + b (mod p), and below p; when none is given, x is not
 * below p or x^3 - 3x + b is no square (Euler's criterion).
 */

#include <string.h>

#include <onrp/join/crypto.h>

#include "fuzz_common.h"

#define WORDS 4

/* 256 bits, the lowest word first. */
struct num {
	uint64_t w[WORDS];
};

static const struct num P = {{0xffffffffffffffffULL, 0x00000000ffffffffULL, 0, 0xffffffff00000001ULL}};
static const struct num B = {{0x3bce3c3e27d2604bULL, 0x651d06b0cc53b0f6ULL, 0xb3ebbd55769886bcULL,
			      0x5ac635d8aa3a93e7ULL}};
/* (p - 1) / 2 */
static const struct num HALF = {{0xffffffffffffffffULL, 0x000000007fffffffULL,
				 0x8000000000000000ULL, 0x7fffffff80000000ULL}};

static struct num from_be(const uint8_t in[32])
{
	struct num r = {{0}};

	for (int i = 0; i < 32; i++) {
		r.w[(31 - i) / 8] |= (uint64_t)in[i] << (8 * ((31 - i) % 8));
	}
	return r;
}

static int cmp(const struct num *a, const struct num *b)
{
	for (int i = WORDS - 1; i >= 0; i--) {
		if (a->w[i] != b->w[i]) {
			return a->w[i] > b->w[i] ? 1 : -1;
		}
	}
	return 0;
}

/* a + b; the carry out. */
static unsigned int add(struct num *r, const struct num *a, const struct num *b)
{
	unsigned __int128 c = 0;

	for (int i = 0; i < WORDS; i++) {
		c += (unsigned __int128)a->w[i] + b->w[i];
		r->w[i] = (uint64_t)c;
		c >>= 64;
	}
	return (unsigned int)c;
}

static void sub(struct num *r, const struct num *a, const struct num *b)
{
	unsigned int borrow = 0;

	for (int i = 0; i < WORDS; i++) {
		uint64_t d = a->w[i] - b->w[i] - borrow;

		borrow = a->w[i] < b->w[i] || (a->w[i] == b->w[i] && borrow) ? 1U : 0U;
		r->w[i] = d;
	}
}

/* a + b mod p, for a and b below p. */
static struct num add_mod(const struct num *a, const struct num *b)
{
	struct num r;

	if (add(&r, a, b) != 0U || cmp(&r, &P) >= 0) {
		sub(&r, &r, &P);
	}
	return r;
}

static struct num sub_mod(const struct num *a, const struct num *b)
{
	struct num r;

	if (cmp(a, b) >= 0) {
		sub(&r, a, b);
	} else {
		sub(&r, &P, b);
		r = add_mod(&r, a);
	}
	return r;
}

/* a * b mod p: b's bits from the top, doubling and adding. */
static struct num mul_mod(const struct num *a, const struct num *b)
{
	struct num r = {{0}};

	for (int i = 255; i >= 0; i--) {
		r = add_mod(&r, &r);
		if ((b->w[i / 64] >> (i % 64)) & 1U) {
			r = add_mod(&r, a);
		}
	}
	return r;
}

static struct num pow_mod(const struct num *a, const struct num *e)
{
	struct num r = {{1}};

	for (int i = 255; i >= 0; i--) {
		r = mul_mod(&r, &r);
		if ((e->w[i / 64] >> (i % 64)) & 1U) {
			r = mul_mod(&r, a);
		}
	}
	return r;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static const struct num one = {{1}}, zero = {{0}};
	uint8_t xb[ONRP_JOIN_P256_LEN] = {0}, yb[ONRP_JOIN_P256_LEN];
	struct num x, y, rhs, t;
	int err;

	memcpy(xb, data, size < sizeof(xb) ? size : sizeof(xb));
	err = onrp_join_p256_y(xb, yb);
	x = from_be(xb);
	if (cmp(&x, &P) >= 0) {
		FUZZ_CHECK(err != 0);
		return 0;
	}
	t = mul_mod(&x, &x);
	rhs = mul_mod(&t, &x); /* x^3 */
	t = add_mod(&x, &x);
	t = add_mod(&t, &x);
	rhs = sub_mod(&rhs, &t); /* - 3x */
	rhs = add_mod(&rhs, &B);
	if (err == 0) {
		y = from_be(yb);
		FUZZ_CHECK(cmp(&y, &P) < 0);
		t = mul_mod(&y, &y);
		FUZZ_CHECK(cmp(&t, &rhs) == 0);
	} else {
		t = pow_mod(&rhs, &HALF); /* 1 for a square, p - 1 for none, 0 for 0 */
		t = add_mod(&t, &one);
		FUZZ_CHECK(cmp(&t, &zero) == 0);
	}
	return 0;
}

static void seeds(void)
{
	/* RFC 9529 3: G_X and G_Y of the trace; then no point, 0 and p - 1 */
	static const uint8_t g_x[32] = {0x8a, 0xf6, 0xf4, 0x30, 0xeb, 0xe1, 0x8d, 0x34,
					0x18, 0x40, 0x17, 0xa9, 0xa1, 0x1b, 0xf5, 0x11,
					0xc8, 0xdf, 0xf8, 0xf8, 0x34, 0x73, 0x0b, 0x96,
					0xc1, 0xb7, 0xc8, 0xdb, 0xca, 0x2f, 0xc3, 0xb6};
	static const uint8_t g_y[32] = {0x41, 0x97, 0x01, 0xd7, 0xf0, 0x0a, 0x26, 0xc2,
					0xdc, 0x58, 0x7a, 0x36, 0xdd, 0x75, 0x25, 0x49,
					0xf3, 0x37, 0x63, 0xc8, 0x93, 0x42, 0x2c, 0x8e,
					0xa0, 0xf9, 0x55, 0xa1, 0x3a, 0x4f, 0xf5, 0xd5};
	static const uint8_t none[32] = {1}, zero[32] = {0};
	static const uint8_t top[32] = {0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x01,
					0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
					0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff,
					0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfe};

	fuzz_seed("g_x", g_x, sizeof(g_x));
	fuzz_seed("g_y", g_y, sizeof(g_y));
	fuzz_seed("one-octet", none, sizeof(none));
	fuzz_seed("zero", zero, sizeof(zero));
	fuzz_seed("p-minus-1", top, sizeof(top));
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	fuzz_seeds(seeds);
	return 0;
}
