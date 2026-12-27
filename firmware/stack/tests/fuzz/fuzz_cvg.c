// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the CVG's decoders (src/cvg/cvg_pdu.c, cvg_arq.c;
 * TS 103 636-5 6.3): the input as a CVG PDU — its IEs one by one, its
 * first SDU or segment, its ARQ signalling. What must hold: every IE and
 * the SDU lie inside the input; the walk ends; an SDU in a Data EP IE
 * and ARQ signalling encode again, and what was encoded decodes to the
 * same.
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg.h>

#include "fuzz_common.h"

#define PDU_MAX 2048U

static void walk(const uint8_t *data, size_t size)
{
	struct onrp_cvg_iter it;
	struct onrp_cvg_ie ie;
	size_t steps = 0;
	int r;

	onrp_cvg_iter_init(&it, data, size);
	while ((r = onrp_cvg_ie_next(&it, &ie)) > 0) {
		FUZZ_CHECK(++steps <= size, "more IEs than octets");
		FUZZ_CHECK(fuzz_inside(data, size, ie.body, ie.len), "an IE outside the PDU");
		FUZZ_CHECK(ie.body + ie.len == data + it.pos && it.pos <= size, "the walk is not at the IE's end");
		FUZZ_CHECK(ie.type <= 0x1FU && ie.mux_tag <= 7U, "a field out of range");
	}
	FUZZ_CHECK(r == 0 || r == -EMSGSIZE || r == -EBADMSG || r == -ENOTSUP, "walk: error %d", r);
}

static void sdu(const uint8_t *data, size_t size)
{
	static uint8_t out[PDU_MAX + 16U];
	struct onrp_cvg_sdu s, s2;
	int r = onrp_cvg_decode(data, size, &s);
	int n;

	if (r != 0) {
		FUZZ_CHECK(r == -ENOENT || r == -EMSGSIZE || r == -EBADMSG || r == -ENOTSUP,
			   "SDU: error %d", r);
		return;
	}
	FUZZ_CHECK(fuzz_inside(data, size, s.data, s.len), "the SDU outside the PDU");
	FUZZ_CHECK(s.sn <= ONRP_CVG_SN_MASK && s.si <= ONRP_CVG_SI_MIDDLE, "a field out of range");
	FUZZ_CHECK(s.has_sn || (s.si == 0 && s.offset == 0), "a segment without a sequence number");
	/* The stack sends one Data EP IE per PDU, without the SDU's length. */
	if (!s.has_ep || !s.has_sn || s.has_total || s.ie_type != ONRP_CVG_IE_DATA_EP) {
		return;
	}
	n = onrp_cvg_data_ep_encode(s.ep, s.si, s.sn, s.offset, s.data, s.len, out, sizeof(out));
	FUZZ_CHECK(n > 0 && (size_t)n <= size + 3U, "a Data EP IE of %zu octets encodes to %d", size, n);
	FUZZ_CHECK(onrp_cvg_decode(out, (size_t)n, &s2) == 0 && s2.has_ep && s2.ep == s.ep &&
			   s2.has_sn && s2.sn == s.sn && s2.si == s.si && s2.offset == s.offset &&
			   !s2.has_total && s2.len == s.len && memcmp(s2.data, s.data, s.len) == 0,
		   "encoded and decoded: another SDU");
	FUZZ_CHECK(s.len <= onrp_cvg_data_ep_room((size_t)n, s.offset != 0 || s.si >= ONRP_CVG_SI_LAST),
		   "the room told is less than what was encoded");
}

static void arq(const uint8_t *data, size_t size)
{
	uint8_t out[ONRP_CVG_ARQ_FB_LEN];
	struct onrp_cvg_arq a, a2;
	int r = onrp_cvg_arq_decode(data, size, &a);
	int n;

	if (r != 0) {
		FUZZ_CHECK(r == -ENOENT || r == -EMSGSIZE || r == -EBADMSG || r == -ENOTSUP,
			   "ARQ: error %d", r);
		return;
	}
	FUZZ_CHECK(a.sn <= ONRP_CVG_SN_MASK, "sequence number %u", a.sn);
	FUZZ_CHECK(a.info == ONRP_CVG_FB_SDU || a.info == ONRP_CVG_FB_UP_TO, "feedback info %u", a.info);
	if (a.info != ONRP_CVG_FB_SDU) {
		return; /* "all up to" is taken, the stack sends "this one" */
	}
	n = a.poll ? onrp_cvg_arq_poll_encode(a.ep, a.sn, out, sizeof(out))
		   : onrp_cvg_arq_fb_encode(a.ep, a.nack, a.sn, out, sizeof(out));
	FUZZ_CHECK(n == (int)ONRP_CVG_ARQ_FB_LEN, "ARQ signalling encodes to %d", n);
	FUZZ_CHECK(onrp_cvg_arq_decode(out, (size_t)n, &a2) == 0 && a2.ep == a.ep &&
			   a2.poll == a.poll && a2.nack == a.nack && a2.info == a.info && a2.sn == a.sn,
		   "encoded and decoded: other ARQ signalling");
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	if (size > PDU_MAX) {
		return -1;
	}
	walk(data, size);
	sdu(data, size);
	arq(data, size);
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	static const uint8_t pay[300] = {1, 2, 3, 4, 5, 6, 7, 8};
	/* Header format 2: a Mux tag with a length and the IE type octet,
	 * then a flow status. */
	static const uint8_t format2[] = {0x73, 0x04, 0x01, 0x00, 0x05, 0xAA, 0x08, 0x01};
	uint8_t out[320];

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	fuzz_seed("complete", out,
		  (size_t)onrp_cvg_data_ep_encode(0x1C74, ONRP_CVG_SI_COMPLETE, 5, 0, pay, 8, out,
						  sizeof(out)));
	fuzz_seed("first-long", out,
		  (size_t)onrp_cvg_data_ep_encode(0x1C74, ONRP_CVG_SI_FIRST, 6, 0, pay, 300, out,
						  sizeof(out)));
	fuzz_seed("last", out,
		  (size_t)onrp_cvg_data_ep_encode(0x1C74, ONRP_CVG_SI_LAST, 6, 300, pay, 20, out,
						  sizeof(out)));
	fuzz_seed("transparent", out, (size_t)onrp_cvg_ep_encode(0x1C6F, pay, 8, out, sizeof(out)));
	fuzz_seed("feedback", out, (size_t)onrp_cvg_arq_fb_encode(0x1C75, true, 0x123, out, sizeof(out)));
	fuzz_seed("format2", format2, sizeof(format2));
	fuzz_seeds_done();
}
