// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * P-256 point decompression: one y for a given x, so that an EDHOC
 * ephemeral key (only its x is sent, RFC 9528 3.7) can go to the PSA
 * ECDH, which takes uncompressed points only.
 *
 *   y^2 = x^3 - 3x + b (mod p),  y = (y^2)^((p+1)/4)  (p = 3 mod 4)
 *
 * Montgomery arithmetic on eight 32-bit limbs (little endian), R =
 * 2^256; -p^-1 mod 2^32 is 1 for this p. Public data only: no need to
 * be constant time. Plain C.
 */

#include <errno.h>
#include <string.h>

#include <onrp/join/crypto.h>

#define LIMBS 8

typedef uint32_t fe[LIMBS];

static const fe P = {0xffffffffU, 0xffffffffU, 0xffffffffU, 0x00000000U,
		     0x00000000U, 0x00000000U, 0x00000001U, 0xffffffffU};
static const fe R2 = {0x00000003U, 0x00000000U, 0xffffffffU, 0xfffffffbU,
		      0xfffffffeU, 0xffffffffU, 0xfffffffdU, 0x00000004U};
static const fe B_R = {0x29c4bddfU, 0xd89cdf62U, 0x78843090U, 0xacf005cdU,
		       0xf7212ed6U, 0xe5a220abU, 0x04874834U, 0xdc30061dU};
static const fe THREE_R = {0x00000003U, 0x00000000U, 0x00000000U, 0xfffffffdU,
			   0xffffffffU, 0xffffffffU, 0xfffffffcU, 0x00000002U};
static const fe ONE_R = {0x00000001U, 0x00000000U, 0x00000000U, 0xffffffffU,
			 0xffffffffU, 0xffffffffU, 0xfffffffeU, 0x00000000U};
/* (p + 1) / 4, big endian */
static const uint8_t EXP[32] = {0x3f, 0xff, 0xff, 0xff, 0xc0, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00,
				0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00,
				0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

static int cmp(const uint32_t *a, const uint32_t *b)
{
	for (int i = LIMBS - 1; i >= 0; i--) {
		if (a[i] != b[i]) {
			return a[i] > b[i] ? 1 : -1;
		}
	}
	return 0;
}

/* r = a - b over the limbs; the borrow out. */
static uint32_t sub(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
	uint64_t borrow = 0;

	for (int i = 0; i < LIMBS; i++) {
		uint64_t d = (uint64_t)a[i] - b[i] - borrow;

		r[i] = (uint32_t)d;
		borrow = (d >> 32) & 1U;
	}
	return (uint32_t)borrow;
}

static void mod_add(fe r, const fe a, const fe b)
{
	uint64_t c = 0;

	for (int i = 0; i < LIMBS; i++) {
		c += (uint64_t)a[i] + b[i];
		r[i] = (uint32_t)c;
		c >>= 32;
	}
	if (c != 0U || cmp(r, P) >= 0) {
		(void)sub(r, r, P);
	}
}

static void mod_sub(fe r, const fe a, const fe b)
{
	if (sub(r, a, b) != 0U) {
		uint64_t c = 0;

		for (int i = 0; i < LIMBS; i++) {
			c += (uint64_t)r[i] + P[i];
			r[i] = (uint32_t)c;
			c >>= 32;
		}
	}
}

/* r = a * b / R mod p (CIOS). */
static void mont_mul(fe r, const fe a, const fe b)
{
	uint32_t t[LIMBS + 2] = {0};

	for (int i = 0; i < LIMBS; i++) {
		uint64_t c = 0;

		for (int j = 0; j < LIMBS; j++) {
			c += (uint64_t)t[j] + (uint64_t)a[j] * b[i];
			t[j] = (uint32_t)c;
			c >>= 32;
		}
		c += t[LIMBS];
		t[LIMBS] = (uint32_t)c;
		t[LIMBS + 1] = (uint32_t)(c >> 32);

		uint32_t m = t[0]; /* t[0] * (-p^-1 mod 2^32), which is 1 */

		c = ((uint64_t)t[0] + (uint64_t)m * P[0]) >> 32;
		for (int j = 1; j < LIMBS; j++) {
			c += (uint64_t)t[j] + (uint64_t)m * P[j];
			t[j - 1] = (uint32_t)c;
			c >>= 32;
		}
		c += t[LIMBS];
		t[LIMBS - 1] = (uint32_t)c;
		t[LIMBS] = t[LIMBS + 1] + (uint32_t)(c >> 32);
	}
	if (t[LIMBS] != 0U || cmp(t, P) >= 0) {
		(void)sub(t, t, P);
	}
	memcpy(r, t, sizeof(fe));
}

static void from_be(fe r, const uint8_t in[32])
{
	for (int i = 0; i < LIMBS; i++) {
		const uint8_t *q = &in[28 - 4 * i];

		r[i] = ((uint32_t)q[0] << 24) | ((uint32_t)q[1] << 16) | ((uint32_t)q[2] << 8) | q[3];
	}
}

static void to_be(uint8_t out[32], const fe a)
{
	for (int i = 0; i < LIMBS; i++) {
		uint8_t *q = &out[28 - 4 * i];

		q[0] = (uint8_t)(a[i] >> 24);
		q[1] = (uint8_t)(a[i] >> 16);
		q[2] = (uint8_t)(a[i] >> 8);
		q[3] = (uint8_t)a[i];
	}
}

int onrp_join_p256_y(const uint8_t x[ONRP_JOIN_P256_LEN], uint8_t y[ONRP_JOIN_P256_LEN])
{
	fe xn, xm, rhs, t, r;
	static const fe one = {1U};

	from_be(xn, x);
	if (cmp(xn, P) >= 0) {
		return -EINVAL;
	}
	mont_mul(xm, xn, R2);       /* x in Montgomery form */
	mont_mul(t, xm, xm);        /* x^2 */
	mont_mul(rhs, t, xm);       /* x^3 */
	mont_mul(t, xm, THREE_R);   /* 3x */
	mod_sub(rhs, rhs, t);       /* x^3 - 3x */
	mod_add(rhs, rhs, B_R);     /* + b */

	memcpy(r, ONE_R, sizeof(fe));
	for (int i = 0; i < 256; i++) {
		mont_mul(r, r, r);
		if ((EXP[i / 8] >> (7 - (i % 8))) & 1U) {
			mont_mul(r, r, rhs);
		}
	}
	mont_mul(t, r, r);
	if (cmp(t, rhs) != 0) {
		return -EINVAL; /* x^3 - 3x + b is no square: x is not on the curve */
	}
	mont_mul(t, r, one); /* out of Montgomery form */
	to_be(y, t);
	return 0;
}
