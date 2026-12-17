// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Resource Allocation IE and Random Access Resource IE — TS 103 636-4
 * cl. 6.4.3.3, 6.4.3.4. Only the μ ≤ 4 layout (8-bit start subslot).
 */

#include "codec.h"

/* Start subslot (8 bit) + Length type (1) / Length (7). */
static void enc_resource(const struct onrp_mac_resource *x, struct mac_wr *w)
{
	w8(w, x->start_subslot);
	w8(w, ((uint32_t)x->len_slots << 7) | x->length);
}

static void dec_resource(struct mac_rd *r, struct onrp_mac_resource *x)
{
	uint8_t o;

	x->start_subslot = r8(r);
	o = r8(r);
	x->len_slots = o >> 7;
	x->length = o & 0x7F;
}

/* Table 6.4.3.3-2: 0010..1011 defined. */
static bool sched_res_failure_valid(uint8_t c)
{
	return c >= 2 && c <= 11;
}

int mac_enc_res_alloc(const struct onrp_mac_res_alloc *x, struct mac_wr *w)
{
	TX_CHECK(x->alloc_type <= ONRP_MAC_ALLOC_DL_UL);
	if (x->alloc_type == ONRP_MAC_ALLOC_RELEASE_ALL) {
		/* Table 6.4.3.3-1: 1 octet, no other fields. */
		w8(w, 0);
		return 0;
	}
	/* Table 6.4.3.3-1: Repeat 101..111 reserved; Repetition "0x0 is not
	 * defined". */
	TX_CHECK(x->repeat <= ONRP_MAC_REPEAT_SUBSLOTS_GROUP);
	TX_CHECK(x->repeat == ONRP_MAC_REPEAT_SINGLE || x->repetition != 0);
	TX_CHECK(x->res[0].length <= 0x7F);
	TX_CHECK(x->alloc_type != ONRP_MAC_ALLOC_DL_UL || x->res[1].length <= 0x7F);
	TX_CHECK(!x->id || short_id_valid(x->short_id));
	TX_CHECK(!x->channel || x->channel_no <= ONRP_MAC_CHANNEL_MAX);
	TX_CHECK(!x->rlf || sched_res_failure_valid(x->sched_res_failure));

	/* Fig. 6.4.3.3-1 octet 0: Allocation type (0-1), Add (2), ID (3),
	 * Repeat (4-6), SFN (7). Octet 1: Channel (0), RLF (1), Reserved. */
	w8(w, ((uint32_t)x->alloc_type << 6) | ((uint32_t)x->add << 5) |
		      ((uint32_t)x->id << 4) | ((uint32_t)x->repeat << 1) | x->sfn);
	w8(w, ((uint32_t)x->channel << 7) | ((uint32_t)x->rlf << 6));
	enc_resource(&x->res[0], w);
	if (x->alloc_type == ONRP_MAC_ALLOC_DL_UL) {
		enc_resource(&x->res[1], w); /* first DL, then UL */
	}
	if (x->id) {
		w16(w, x->short_id);
	}
	if (x->repeat != ONRP_MAC_REPEAT_SINGLE) {
		w8(w, x->repetition);
		w8(w, x->validity);
	}
	if (x->sfn) {
		w8(w, x->sfn_value);
	}
	if (x->channel) {
		w_channel(w, x->channel_no);
	}
	if (x->rlf) {
		w8(w, x->sched_res_failure); /* Reserved (4), timer (4) */
	}
	return 0;
}

int mac_dec_res_alloc(struct mac_rd *r, struct onrp_mac_res_alloc *x)
{
	uint8_t o = r8(r);

	x->alloc_type = o >> 6;
	if (x->alloc_type == ONRP_MAC_ALLOC_RELEASE_ALL) {
		/* "Other bits in the bitmap shall be ignored." */
		return 0;
	}
	x->add = (o >> 5) & 1;
	x->id = (o >> 4) & 1;
	x->repeat = (o >> 1) & 0x7;
	x->sfn = o & 1;
	o = r8(r);
	x->channel = o >> 7;
	x->rlf = (o >> 6) & 1;
	dec_resource(r, &x->res[0]);
	if (x->alloc_type == ONRP_MAC_ALLOC_DL_UL) {
		dec_resource(r, &x->res[1]);
	}
	if (x->id) {
		x->short_id = r16(r);
	}
	if (x->repeat != ONRP_MAC_REPEAT_SINGLE) {
		x->repetition = r8(r);
		x->validity = r8(r);
	}
	if (x->sfn) {
		x->sfn_value = r8(r);
	}
	if (x->channel) {
		x->channel_no = r_channel(r);
	}
	if (x->rlf) {
		x->sched_res_failure = r8(r) & 0xF;
	}
	RX_CHECK(x->repeat <= ONRP_MAC_REPEAT_SUBSLOTS_GROUP);
	RX_CHECK(x->repeat == ONRP_MAC_REPEAT_SINGLE || x->repetition != 0);
	RX_CHECK(!x->id || short_id_valid(x->short_id));
	RX_CHECK(!x->rlf || sched_res_failure_valid(x->sched_res_failure));
	return 0;
}

int mac_enc_rach(const struct onrp_mac_rach *x, struct mac_wr *w)
{
	/* Table 6.4.3.4-1: Repeat 11 reserved. */
	TX_CHECK(x->repeat <= ONRP_MAC_REPEAT_SUBSLOTS);
	TX_CHECK(x->repeat == ONRP_MAC_REPEAT_SINGLE || x->repetition != 0);
	TX_CHECK(x->res.length <= 0x7F);
	TX_CHECK(x->max_rach_length <= 0xF && x->response_window <= 0xF);
	TX_CHECK(x->cw_min_sig <= 7 && x->cw_max_sig <= 7);
	TX_CHECK(!x->channel || x->channel_no <= ONRP_MAC_CHANNEL_MAX);
	TX_CHECK(!x->chan2 || x->channel2_no <= ONRP_MAC_CHANNEL_MAX);

	/* Fig. 6.4.3.4-1 octet 0: Reserved (0-2), Repeat (3-4), SFN (5),
	 * Channel (6), Chan_2 (7). */
	w8(w, ((uint32_t)x->repeat << 3) | ((uint32_t)x->sfn << 2) |
		      ((uint32_t)x->channel << 1) | x->chan2);
	enc_resource(&x->res, w);
	/* Octet 3: MAX Len type (0), MAX RACH Length (1-4), CWmin_sig (5-7). */
	w8(w, ((uint32_t)x->max_len_slots << 7) | ((uint32_t)x->max_rach_length << 3) |
		      x->cw_min_sig);
	/* Octet 4: DECT_Delay (0), Response window (1-4), CWmax_sig (5-7). */
	w8(w, ((uint32_t)x->dect_delay << 7) | ((uint32_t)x->response_window << 3) |
		      x->cw_max_sig);
	if (x->repeat != ONRP_MAC_REPEAT_SINGLE) {
		w8(w, x->repetition);
		w8(w, x->validity);
	}
	if (x->sfn) {
		w8(w, x->sfn_value);
	}
	if (x->channel) {
		w_channel(w, x->channel_no);
	}
	if (x->chan2) {
		w_channel(w, x->channel2_no);
	}
	return 0;
}

int mac_dec_rach(struct mac_rd *r, struct onrp_mac_rach *x)
{
	uint8_t o = r8(r);

	x->repeat = (o >> 3) & 0x3;
	x->sfn = (o >> 2) & 1;
	x->channel = (o >> 1) & 1;
	x->chan2 = o & 1;
	dec_resource(r, &x->res);
	o = r8(r);
	x->max_len_slots = o >> 7;
	x->max_rach_length = (o >> 3) & 0xF;
	x->cw_min_sig = o & 0x7;
	o = r8(r);
	x->dect_delay = o >> 7;
	x->response_window = (o >> 3) & 0xF;
	x->cw_max_sig = o & 0x7;
	if (x->repeat != ONRP_MAC_REPEAT_SINGLE) {
		x->repetition = r8(r);
		x->validity = r8(r);
	}
	if (x->sfn) {
		x->sfn_value = r8(r);
	}
	if (x->channel) {
		x->channel_no = r_channel(r);
	}
	if (x->chan2) {
		x->channel2_no = r_channel(r);
	}
	RX_CHECK(x->repeat <= ONRP_MAC_REPEAT_SUBSLOTS);
	RX_CHECK(x->repeat == ONRP_MAC_REPEAT_SINGLE || x->repetition != 0);
	return 0;
}
