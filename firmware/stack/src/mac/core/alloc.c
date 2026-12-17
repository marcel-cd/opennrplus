// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Allocation arithmetic (R1; TS 103 636-4 5.4.2, 6.4.3.3). An
 * allocation is one block every `repeat` frames from frame `first`. Two
 * periodic sets of frames {a + i·p} and {b + j·q} meet exactly when
 * a ≡ b (mod gcd(p, q)) (Chinese remainder theorem), so clashes with
 * other children, beacon frames and door frames are decided without
 * walking the frames. Pure functions.
 */

#include <onrp/mac/core.h>

#include "assoc_priv.h"

uint32_t mac_gcd(uint32_t a, uint32_t b)
{
	while (b != 0) {
		uint32_t t = a % b;

		a = b;
		b = t;
	}
	return a;
}

bool mac_alloc_meets(const struct onrp_mac_alloc *a, uint32_t phase, uint32_t period)
{
	if (!a->valid || a->repeat == 0 || period == 0) {
		return false;
	}

	uint32_t g = mac_gcd(a->repeat, period);

	return a->first % g == phase % g;
}

bool mac_alloc_clash(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a,
		     const struct onrp_mac_alloc *b)
{
	/* Blocks of two grids (part lengths) clash where their subslots,
	 * guard included, overlap in a common frame. */
	return a->valid && b->valid && (mac_alloc_span(fm, a) & mac_alloc_span(fm, b)) != 0 &&
	       mac_alloc_meets(a, b->first % b->repeat, b->repeat);
}

uint32_t mac_alloc_next(const struct onrp_mac_alloc *a, uint32_t f)
{
	if (f <= a->first || a->repeat == 0) {
		return a->first;
	}

	uint32_t k = (f - a->first + a->repeat - 1U) / a->repeat;

	return a->first + k * a->repeat;
}

bool mac_alloc_in(const struct onrp_mac_alloc *a, uint32_t f)
{
	return a->valid && a->repeat != 0 && f >= a->first && (f - a->first) % a->repeat == 0;
}

bool mac_alloc_listen(const struct onrp_mac_alloc *a, uint32_t f)
{
	uint32_t every = a->listen_every != 0 ? a->listen_every : 1U;

	return mac_alloc_in(a, f) && ((f - a->first) / a->repeat) % every == 0;
}

/* The 32-bit finaliser of MurmurHash3 (public domain): every bit of the
 * Long RD ID moves the position, so consecutive IDs spread. */
uint32_t mac_alloc_hash(uint32_t long_id)
{
	uint32_t h = long_id;

	h ^= h >> 16;
	h *= 0x85EBCA6BU;
	h ^= h >> 13;
	h *= 0xC2B2AE35U;
	h ^= h >> 16;
	return h;
}

void mac_alloc_ie(const struct onrp_mac_alloc *a, const struct onrp_mac_fmap_info *fm,
		  struct onrp_mac_ie_val *v)
{
	*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_RES_ALLOC};
	/* Table 6.4.3.3-1: 11 = DL + UL, the first resource is DL; a new
	 * allocation replacing any previous one (Add 0); unicast, so no
	 * Short RD ID (ID 0, R1). Repeat every Repetition frames from the
	 * frame with SFN value (its next occurrence), Validity 0xFF:
	 * until changed. Lengths in subslots, as sent (digest 9.5). */
	v->res_alloc.alloc_type = ONRP_MAC_ALLOC_DL_UL;
	v->res_alloc.repeat = ONRP_MAC_REPEAT_FRAMES;
	v->res_alloc.sfn = true;
	v->res_alloc.sfn_value = (uint8_t)a->first;
	v->res_alloc.res[0] = (struct onrp_mac_resource){
		.start_subslot = mac_alloc_dl(fm, a), .length = a->part};
	v->res_alloc.res[1] = (struct onrp_mac_resource){
		.start_subslot = mac_alloc_ul(fm, a), .length = a->part};
	v->res_alloc.repetition = a->repeat;
	v->res_alloc.validity = 0xFF;
}
