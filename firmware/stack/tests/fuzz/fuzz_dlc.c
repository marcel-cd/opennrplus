// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the DLC's decoders (src/dlc/; TS 103 636-5 5.3): the
 * input as a DLC PDU, as a routing header and as a DLC Extension header
 * chain. What must hold: what a decoder gives lies inside the input; a
 * header that decodes encodes again, and what was encoded decodes and
 * encodes to the same octets.
 */

#include <errno.h>
#include <string.h>

#include <onrp/dlc.h>

#include "fuzz_common.h"

#define OUT_MAX 2048U

/* A reserved QoS code is taken (it only ranks the packet) and never sent. */
static bool qos_sent(uint8_t q)
{
	return q == ONRP_DLC_QOS_LOW || q == ONRP_DLC_QOS_HIGH || q == ONRP_DLC_QOS_SIGNALLING;
}

static void pdu(const uint8_t *data, size_t size)
{
	uint8_t out[4];
	struct onrp_dlc_pdu p, p2;
	int r = onrp_dlc_pdu_decode(data, size, &p);
	int n;

	if (r != 0) {
		FUZZ_CHECK(r == -EMSGSIZE || r == -EBADMSG || r == -ENOTSUP, "PDU: error %d", r);
		return;
	}
	FUZZ_CHECK(fuzz_inside(data, size, p.sdu, p.sdu_len) && p.sdu + p.sdu_len == data + size,
		   "the SDU is not the rest of the PDU");
	FUZZ_CHECK(p.si <= ONRP_DLC_SI_MIDDLE && p.sn <= ONRP_DLC_SN_MASK, "a field out of range");
	if (p.service == 0) {
		n = onrp_dlc_hdr0_encode(p.routed, out, sizeof(out));
	} else if (p.ext) {
		n = onrp_dlc_hdr1_ext_encode(p.si, p.sn, p.offset, out, sizeof(out));
	} else {
		n = onrp_dlc_hdr1_encode(p.routed, p.si, p.sn, p.offset, out, sizeof(out));
	}
	FUZZ_CHECK(n > 0 && (size_t)n == size - p.sdu_len, "header of %zu octets encodes to %d",
		   size - p.sdu_len, n);
	FUZZ_CHECK(onrp_dlc_pdu_decode(out, (size_t)n, &p2) == 0 && p2.ie_type == p.ie_type &&
			   p2.service == p.service && p2.routed == p.routed && p2.ext == p.ext &&
			   p2.si == p.si && p2.sn == p.sn && p2.offset == p.offset && p2.sdu_len == 0,
		   "encoded and decoded: another header");
}

static void route(const uint8_t *data, size_t size)
{
	uint8_t out[32], again[32];
	struct onrp_dlc_route r, r2;
	int n = onrp_dlc_route_decode(data, size, &r);
	int k;

	if (n < 0) {
		FUZZ_CHECK(n == -EMSGSIZE || n == -EBADMSG, "routing header: error %d", n);
		return;
	}
	FUZZ_CHECK(n >= 2 && (size_t)n <= size, "%d octets taken of %zu", n, size);
	FUZZ_CHECK(r.src != 0 && r.dst != 0, "the reserved address 0 taken");
	k = onrp_dlc_route_encode(&r, out, sizeof(out));
	FUZZ_CHECK((k > 0) == qos_sent(r.qos), "QoS %u: encode gives %d", r.qos, k);
	if (k < 0) {
		return;
	}
	FUZZ_CHECK(k == n && onrp_dlc_route_len(&r) == n, "decoded %d octets, encoded %d", n, k);
	FUZZ_CHECK(onrp_dlc_route_decode(out, (size_t)k, &r2) == k, "the encoded header does not decode");
	FUZZ_CHECK(onrp_dlc_route_encode(&r2, again, sizeof(again)) == k &&
			   memcmp(out, again, (size_t)k) == 0,
		   "encoded twice: other octets");
	FUZZ_CHECK(onrp_dlc_route_decode(out, (size_t)k - 1U, &r2) < 0, "decodes cut short");
}

static void ext(const uint8_t *data, size_t size)
{
	static uint8_t out[OUT_MAX], again[OUT_MAX];
	struct onrp_dlc_ext x, x2;
	int r = onrp_dlc_ext_decode(data, size, &x);
	int n;

	if (r != 0) {
		FUZZ_CHECK(r == -EMSGSIZE || r == -EBADMSG, "chain: error %d", r);
		return;
	}
	FUZZ_CHECK(x.n_hops <= ONRP_DLC_NEXT_HOPS_MAX, "%u Next Hop Addresses", x.n_hops);
	FUZZ_CHECK(x.kind == ONRP_DLC_EXT_CVG || x.kind == ONRP_DLC_EXT_ROUTE_REG ||
			   x.kind == ONRP_DLC_EXT_ROUTE_ERR,
		   "the chain ends in element %u", x.kind);
	if (x.kind == ONRP_DLC_EXT_CVG) {
		FUZZ_CHECK(fuzz_inside(data, size, x.cvg, x.cvg_len), "the CVG PDU outside the input");
	}
	n = onrp_dlc_ext_encode(&x, out, sizeof(out));
	FUZZ_CHECK((n > 0) == qos_sent(x.route.qos), "QoS %u: encode gives %d", x.route.qos, n);
	if (n < 0) {
		return;
	}
	FUZZ_CHECK(onrp_dlc_ext_encode(&x, NULL, 0) == n && (size_t)n <= size,
		   "%zu octets decoded, %d encoded", size, n);
	FUZZ_CHECK(onrp_dlc_ext_decode(out, (size_t)n, &x2) == 0 && x2.n_hops == x.n_hops &&
			   x2.kind == x.kind && x2.cvg_len == x.cvg_len && x2.sr_id == x.sr_id &&
			   x2.err_reason == x.err_reason && x2.err_addr == x.err_addr &&
			   memcmp(x2.hop, x.hop, sizeof(x.hop)) == 0,
		   "encoded and decoded: another chain");
	FUZZ_CHECK(onrp_dlc_ext_encode(&x2, again, sizeof(again)) == n &&
			   memcmp(out, again, (size_t)n) == 0,
		   "encoded twice: other octets");
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	if (size > OUT_MAX) {
		return -1;
	}
	pdu(data, size);
	route(data, size);
	ext(data, size);
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	static const uint8_t cvg[] = {0x42, 0x06, 0x1C, 0x74, 0x00, 0x05, 0xAA, 0xBB};
	const struct onrp_dlc_route up = {.qos = ONRP_DLC_QOS_LOW, .hops = ONRP_DLC_HOPS_COUNT,
					  .dest_add = ONRP_DLC_ADDR_TO_BACKEND, .has_delay = true,
					  .src = 0x201, .hop_count = 1, .delay_us = 1500};
	const struct onrp_dlc_route hop = {.qos = ONRP_DLC_QOS_SIGNALLING, .hops = ONRP_DLC_HOPS_BOTH,
					   .type = ONRP_DLC_ROUTE_LOCAL_FLOOD, .src = 0x100, .dst = 0x201,
					   .hop_count = 1, .hop_limit = 1, .seq = 9};
	struct onrp_dlc_ext x = {.n_hops = 2, .hop = {0x202, 0x203}, .kind = ONRP_DLC_EXT_CVG,
				 .route = {.qos = ONRP_DLC_QOS_LOW, .dest_add = ONRP_DLC_ADDR_FROM_BACKEND,
					   .type = ONRP_DLC_ROUTE_SOURCE, .dst = 0x203},
				 .cvg = cvg, .cvg_len = sizeof(cvg)};
	uint8_t out[96];
	int n, k;

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	fuzz_seed("route-uplink", out, (size_t)onrp_dlc_route_encode(&up, out, sizeof(out)));
	fuzz_seed("route-neighbour", out, (size_t)onrp_dlc_route_encode(&hop, out, sizeof(out)));
	n = onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_COMPLETE, 0x155, 0, out, sizeof(out));
	k = onrp_dlc_route_encode(&up, out + n, sizeof(out) - (size_t)n);
	memcpy(out + n + k, cvg, sizeof(cvg));
	fuzz_seed("pdu-routed", out, (size_t)(n + k) + sizeof(cvg));
	n = onrp_dlc_hdr1_encode(false, ONRP_DLC_SI_LAST, 0x3FF, 40, out, sizeof(out));
	fuzz_seed("pdu-segment", out, (size_t)n);
	fuzz_seed("chain-cvg", out, (size_t)onrp_dlc_ext_encode(&x, out, sizeof(out)));
	x.kind = ONRP_DLC_EXT_ROUTE_REG;
	x.n_hops = 0;
	x.sr_id = 0x100;
	fuzz_seed("chain-register", out, (size_t)onrp_dlc_ext_encode(&x, out, sizeof(out)));
	n = onrp_dlc_hdr1_ext_encode(ONRP_DLC_SI_COMPLETE, 1, 0, out, sizeof(out));
	x.kind = ONRP_DLC_EXT_CVG;
	k = onrp_dlc_ext_encode(&x, out + n, sizeof(out) - (size_t)n);
	fuzz_seed("pdu-chain", out, (size_t)(n + k));
	fuzz_seeds_done();
}
