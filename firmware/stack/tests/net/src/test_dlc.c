// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * DLC header and routing header, TS 103 636-5 V2.2.1 cl. 5.3.2, 5.3.3.1,
 * 5.3.4. The expected octets are built by hand from Figures 5.3.2-1,
 * 5.3.3.1-1, 5.3.4-1 and Tables 5.3.1-1, 5.3.4-1/-2, not from the encoder.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/dlc.h>

/* Field by field: the structs have padding. */
static void route_equal(const struct onrp_dlc_route *a, const struct onrp_dlc_route *b)
{
	zassert_equal(a->qos, b->qos);
	zassert_equal(a->hops, b->hops);
	zassert_equal(a->dest_add, b->dest_add);
	zassert_equal(a->type, b->type);
	zassert_equal(a->has_delay, b->has_delay);
	zassert_equal(a->src, b->src, "src 0x%08x", a->src);
	zassert_equal(a->dst, b->dst, "dst 0x%08x", a->dst);
	zassert_equal(a->hop_count, b->hop_count);
	zassert_equal(a->hop_limit, b->hop_limit);
	zassert_equal(a->delay_us, b->delay_us);
	zassert_equal(a->seq, b->seq);
}

/* r encodes to exactly expect[0..n), decodes back to want (r with the
 * implied addresses), every shorter input is -EMSGSIZE and every
 * shorter output buffer -ENOBUFS. */
static void check_route(const struct onrp_dlc_route *r, const struct onrp_dlc_route *want,
			const uint8_t *expect, size_t n)
{
	uint8_t buf[32];
	struct onrp_dlc_route out;

	zassert_equal(onrp_dlc_route_len(r), (int)n, "length");
	zassert_equal(onrp_dlc_route_encode(r, NULL, 0), (int)n, "length, NULL buffer");
	zassert_equal(onrp_dlc_route_encode(r, buf, sizeof(buf)), (int)n, "encode");
	zassert_mem_equal(buf, expect, n, "octets");
	zassert_equal(onrp_dlc_route_decode(expect, n, &out), (int)n, "decode");
	route_equal(&out, want);
	for (size_t i = 0; i < n; i++) {
		zassert_equal(onrp_dlc_route_decode(expect, i, &out), -EMSGSIZE, "len %zu", i);
		zassert_equal(onrp_dlc_route_encode(r, buf, i), -ENOBUFS, "cap %zu", i);
	}
}

ZTEST(dlc, test_hdr0)
{
	uint8_t b[2] = {0xFF, 0xFF};
	struct onrp_dlc_pdu p;
	/* IE Type 0000 / 0001 in bits 0-3, Reserved 0000 (Figure 5.3.2-1). */
	const uint8_t routed[] = {0x00, 0xAA};
	const uint8_t direct[] = {0x1F, 0xBB}; /* reserved bits set: ignored */

	zassert_equal(onrp_dlc_hdr0_encode(true, b, 1), 1);
	zassert_equal(b[0], 0x00);
	zassert_equal(onrp_dlc_hdr0_encode(false, b, 1), 1);
	zassert_equal(b[0], 0x10);
	zassert_equal(onrp_dlc_hdr0_encode(true, NULL, 0), 1);
	zassert_equal(onrp_dlc_hdr0_encode(true, b, 0), -ENOBUFS);

	zassert_ok(onrp_dlc_pdu_decode(routed, sizeof(routed), &p));
	zassert_equal(p.ie_type, ONRP_DLC_IE_DATA0_ROUTED);
	zassert_equal(p.service, 0);
	zassert_true(p.routed);
	zassert_equal(p.sdu, &routed[1]);
	zassert_equal(p.sdu_len, 1);
	zassert_ok(onrp_dlc_pdu_decode(direct, sizeof(direct), &p));
	zassert_equal(p.ie_type, ONRP_DLC_IE_DATA0);
	zassert_false(p.routed);
	zassert_equal(p.sdu_len, 1);
	zassert_equal(onrp_dlc_pdu_decode(direct, 0, &p), -EMSGSIZE);
}

ZTEST(dlc, test_hdr_service_1_to_3)
{
	struct onrp_dlc_pdu p;
	/* IE Type 0010, SI 00, SN 0x345: 0010 00 11 | 0100 0101. */
	const uint8_t whole[] = {0x23, 0x45, 0x99};
	/* IE Type 0011, SI 01 (first segment), SN 0: no offset. */
	const uint8_t first[] = {0x34, 0x00, 0x99};
	/* IE Type 0010, SI 10 (last), SN 0x3FF, Segmentation offset 0x0123. */
	const uint8_t last[] = {0x2B, 0xFF, 0x01, 0x23, 0x99, 0x98};

	zassert_ok(onrp_dlc_pdu_decode(whole, sizeof(whole), &p));
	zassert_equal(p.ie_type, ONRP_DLC_IE_DATA_ROUTED);
	zassert_equal(p.service, 1);
	zassert_true(p.routed);
	zassert_equal(p.si, ONRP_DLC_SI_COMPLETE);
	zassert_equal(p.sn, 0x345);
	zassert_equal(p.sdu, &whole[2]);
	zassert_equal(p.sdu_len, 1);
	zassert_equal(onrp_dlc_pdu_decode(whole, 1, &p), -EMSGSIZE);
	zassert_ok(onrp_dlc_pdu_decode(first, sizeof(first), &p));
	zassert_false(p.routed);
	zassert_equal(p.si, ONRP_DLC_SI_FIRST);
	zassert_equal(p.offset, 0);
	zassert_equal(p.sdu_len, 1);
	zassert_ok(onrp_dlc_pdu_decode(last, sizeof(last), &p));
	zassert_equal(p.si, ONRP_DLC_SI_LAST);
	zassert_equal(p.sn, 0x3FF);
	zassert_equal(p.offset, 0x0123);
	zassert_equal(p.sdu, &last[4]);
	zassert_equal(p.sdu_len, 2);
	zassert_equal(onrp_dlc_pdu_decode(last, 3, &p), -EMSGSIZE, "offset cut");
}

ZTEST(dlc, test_hdr1_encode)
{
	uint8_t b[4];

	/* 5.2.4: complete and first segment 2 octets, last / middle 4. */
	zassert_equal(onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_COMPLETE, 0x345, 0, b, sizeof(b)), 2);
	zassert_mem_equal(b, ((const uint8_t[]){0x23, 0x45}), 2);
	zassert_equal(onrp_dlc_hdr1_encode(false, ONRP_DLC_SI_FIRST, 0, 0, b, sizeof(b)), 2);
	zassert_mem_equal(b, ((const uint8_t[]){0x34, 0x00}), 2);
	zassert_equal(onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_LAST, 0x3FF, 0x0123, b, sizeof(b)), 4);
	zassert_mem_equal(b, ((const uint8_t[]){0x2B, 0xFF, 0x01, 0x23}), 4);
	zassert_equal(onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_MIDDLE, 1, 25, b, sizeof(b)), 4);
	zassert_mem_equal(b, ((const uint8_t[]){0x2C, 0x01, 0x00, 0x19}), 4);
	zassert_equal(onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_LAST, 1, 25, NULL, 0), 4);
	zassert_equal(onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_LAST, 1, 25, b, 3), -ENOBUFS);
	zassert_equal(onrp_dlc_hdr1_encode(true, 4, 1, 0, b, sizeof(b)), -EINVAL);
	zassert_equal(onrp_dlc_hdr1_encode(true, 0, 0x400, 0, b, sizeof(b)), -EINVAL, "11 bits");
}

ZTEST(dlc, test_hdr_other_types)
{
	struct onrp_dlc_pdu p;

	for (unsigned int t = 0; t < 16; t++) {
		const uint8_t b[] = {(uint8_t)(t << 4), 0x00, 0x00};
		/* 0110 with a DLC Extension header decodes (downlink over routers, D1). */
		int want = (t <= 0x3 || t == 0x6) ? 0 : (t <= 0x5 || t == 0xE) ? -ENOTSUP : -EBADMSG;

		zassert_equal(onrp_dlc_pdu_decode(b, sizeof(b), &p), want, "IE Type %u", t);
	}
}

ZTEST(dlc, test_route_uplink)
{
	/* 5.2.8.2: QoS 000, no Delay; Hop 00, Dest_Add 010, type 000; source. */
	const uint8_t v[] = {0x00, 0x10, 0x12, 0x34, 0x56, 0x78};
	const struct onrp_dlc_route r = {
		.dest_add = ONRP_DLC_ADDR_TO_BACKEND, .type = ONRP_DLC_ROUTE_UPLINK, .src = 0x12345678,
	};
	struct onrp_dlc_route want = r;

	want.dst = 0xFFFFFFFE;
	check_route(&r, &want, v, sizeof(v));
}

ZTEST(dlc, test_route_downlink)
{
	/* 5.2.8.3: QoS 110 (signalling); Dest_Add 011, type 011; destination. */
	const uint8_t v[] = {0x0C, 0x1B, 0xCA, 0xFE, 0x00, 0x01};
	const struct onrp_dlc_route r = {
		.qos = ONRP_DLC_QOS_SIGNALLING, .dest_add = ONRP_DLC_ADDR_FROM_BACKEND,
		.type = ONRP_DLC_ROUTE_DL_FLOOD, .dst = 0xCAFE0001,
	};
	struct onrp_dlc_route want = r;

	want.src = 0xFFFFFFFE;
	check_route(&r, &want, v, sizeof(v));
}

ZTEST(dlc, test_route_all_fields)
{
	/* QoS 011 + Delay; Hop 10, Dest_Add 000, type 101; source,
	 * destination, Hop-count 2, Hop-limit 5, Delay 0x01020304 us, SN 0x7F. */
	const uint8_t v[] = {0x07, 0x85, 0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22,
			     0x02, 0x05, 0x01, 0x02, 0x03, 0x04, 0x7F};
	const struct onrp_dlc_route r = {
		.qos = ONRP_DLC_QOS_HIGH, .has_delay = true, .hops = ONRP_DLC_HOPS_BOTH,
		.dest_add = ONRP_DLC_ADDR_BOTH, .type = ONRP_DLC_ROUTE_LOCAL_FLOOD,
		.src = 0x11111111, .dst = 0x22222222, .hop_count = 2, .hop_limit = 5,
		.delay_us = 0x01020304, .seq = 0x7F,
	};

	check_route(&r, &r, v, sizeof(v));
}

ZTEST(dlc, test_route_implied_addresses)
{
	/* Hop 01, Dest_Add 001 (to broadcast), type 011: source, Hop-count. */
	const uint8_t bc[] = {0x00, 0x4B, 0x00, 0x00, 0x00, 0x09, 0x01};
	/* Dest_Add 100: from the backend to broadcast, no address at all. */
	const uint8_t bb[] = {0x00, 0x23};
	const struct onrp_dlc_route r1 = {
		.hops = ONRP_DLC_HOPS_COUNT, .dest_add = ONRP_DLC_ADDR_TO_BROADCAST,
		.type = ONRP_DLC_ROUTE_DL_FLOOD, .src = 9, .hop_count = 1,
	};
	const struct onrp_dlc_route r2 = {
		.dest_add = ONRP_DLC_ADDR_BACKEND_BROADCAST, .type = ONRP_DLC_ROUTE_DL_FLOOD,
	};
	struct onrp_dlc_route w1 = r1, w2 = r2;

	w1.dst = 0xFFFFFFFF;
	w2.src = 0xFFFFFFFE;
	w2.dst = 0xFFFFFFFF;
	check_route(&r1, &w1, bc, sizeof(bc));
	check_route(&r2, &w2, bb, sizeof(bb));
}

ZTEST(dlc, test_route_reserved)
{
	struct onrp_dlc_route out;
	uint8_t buf[16];
	struct onrp_dlc_route r = {
		.dest_add = ONRP_DLC_ADDR_TO_BACKEND, .type = ONRP_DLC_ROUTE_UPLINK, .src = 1,
	};
	/* Hop 11, Dest_Add 101, routing types 001 / 010 / 110 / 111: reserved. */
	const uint8_t hop3[] = {0x00, 0xD0, 0, 0, 0, 1, 0, 0};
	const uint8_t dest5[] = {0x00, 0x28, 0, 0, 0, 1, 0, 0, 0, 2};
	const uint8_t types[] = {1, 2, 6, 7};
	/* A reserved QoS (001) is kept; the reserved bits 0-3 are ignored. */
	const uint8_t qos1[] = {0xF2, 0x10, 0, 0, 0, 1};
	/* The reserved address 0 never travels. */
	const uint8_t zero[] = {0x00, 0x10, 0, 0, 0, 0};

	zassert_equal(onrp_dlc_route_decode(hop3, sizeof(hop3), &out), -EBADMSG);
	zassert_equal(onrp_dlc_route_decode(dest5, sizeof(dest5), &out), -EBADMSG);
	for (size_t i = 0; i < sizeof(types); i++) {
		const uint8_t t[] = {0x00, (uint8_t)(0x10 | types[i]), 0, 0, 0, 1};

		zassert_equal(onrp_dlc_route_decode(t, sizeof(t), &out), -EBADMSG, "%u", types[i]);
		r.type = types[i];
		zassert_equal(onrp_dlc_route_encode(&r, buf, sizeof(buf)), -EINVAL);
	}
	r.type = ONRP_DLC_ROUTE_UPLINK;
	zassert_equal(onrp_dlc_route_decode(qos1, sizeof(qos1), &out), 6);
	zassert_equal(out.qos, 1);
	zassert_equal(onrp_dlc_route_decode(zero, sizeof(zero), &out), -EBADMSG);
	r.qos = 1;
	zassert_equal(onrp_dlc_route_encode(&r, buf, sizeof(buf)), -EINVAL, "TX: reserved QoS");
	r.qos = 0;
	r.hops = 3;
	zassert_equal(onrp_dlc_route_encode(&r, buf, sizeof(buf)), -EINVAL);
	r.hops = 0;
	r.dest_add = 5;
	zassert_equal(onrp_dlc_route_encode(&r, buf, sizeof(buf)), -EINVAL);
	r.dest_add = ONRP_DLC_ADDR_TO_BACKEND;
	r.src = 0;
	zassert_equal(onrp_dlc_route_encode(&r, buf, sizeof(buf)), -EINVAL);
}

ZTEST_SUITE(dlc, NULL, NULL, NULL, NULL, NULL);
