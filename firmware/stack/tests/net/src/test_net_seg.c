// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG service type 2, segmentation and reassembly (TS 103 636-5 6.2.7,
 * 6.2.8; net_seg.c): where the segments cut at the MAC SDU sizes of MCS2
 * (47 up, 40 down) and MCS1 (27), the SI and offsets, each segment a
 * complete DLC SDU with its own routing header, any order, duplicates
 * (6.2.5), a lost segment discarded by the timer, two sources
 * interleaved, no buffer, too long.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "net_test.h"

#define MAX_SEGS 20

struct segs {
	int n;
	uint8_t pdu[MAX_SEGS][64];
	size_t len[MAX_SEGS];
};

/* A 100-octet payload from `n` to `dst` cut for `mac_max`, CVG SN cvg_sn,
 * DLC SNs from 0x100 on. */
static void cut(const struct onrp_net *n, uint32_t dst, size_t mac_max, uint16_t cvg_sn,
		struct segs *s)
{
	uint8_t payload[100];
	size_t off = 0, taken;

	for (size_t i = 0; i < sizeof(payload); i++) {
		payload[i] = (uint8_t)(i + 1U);
	}
	s->n = 0;
	while (off < sizeof(payload)) {
		zassert_true(s->n < MAX_SEGS);
		int l = onrp_net_pdu_build(n, dst, ONRP_CVG_EP_ENVELOPE, cvg_sn, (uint16_t)(0x100 + s->n),
					   0, payload, sizeof(payload), off, mac_max, s->pdu[s->n],
					   sizeof(s->pdu[0]), &taken);

		zassert_true(l > 0 && (size_t)l <= mac_max, "segment %d: %d", s->n, l);
		s->len[s->n++] = (size_t)l;
		off += taken;
	}
}

static int feed(uint32_t peer, const struct segs *s, int i, uint32_t t, struct onrp_net_rx *rx)
{
	return onrp_net_rx(&sink, peer, s->pdu[i], s->len[i], t, rx);
}

static void check_payload(const struct onrp_net_rx *rx)
{
	zassert_equal(rx->len, 100);
	for (size_t i = 0; i < 100; i++) {
		zassert_equal(rx->data[i], (uint8_t)(i + 1U), "octet %zu", i);
	}
}

ZTEST(net_seg, test_cut_uplink)
{
	struct onrp_net_rx rx;
	struct segs s;
	struct onrp_dlc_pdu p;
	struct onrp_dlc_route r;
	struct onrp_cvg_sdu c;
	/* MCS2 up: 47 - DLC 2 - routing 11 = 34 for the Data EP IE: 28
	 * octets in the first (6-octet header), 26 in the others (8, with
	 * the offset). 100 = 28 + 26 + 26 + 20. */
	const uint8_t si[] = {ONRP_CVG_SI_FIRST, ONRP_CVG_SI_MIDDLE, ONRP_CVG_SI_MIDDLE,
			      ONRP_CVG_SI_LAST};
	const uint16_t off[] = {0, 28, 54, 80};

	cut(&pt, BACKEND, 47, 5, &s);
	zassert_equal(s.n, 4);
	for (int i = 0; i < s.n; i++) {
		/* 5.2.3.1: every segment is a complete DLC SDU of its own ... */
		zassert_ok(onrp_dlc_pdu_decode(s.pdu[i], s.len[i], &p));
		zassert_equal(p.si, ONRP_DLC_SI_COMPLETE);
		zassert_equal(p.sn, 0x100 + i);
		zassert_true(p.routed);
		/* ... with its own routing header (a router forwards it as it
		 * is), then the Data EP IE of the segment. */
		int k = onrp_dlc_route_decode(p.sdu, p.sdu_len, &r);

		zassert_equal(k, 11);
		zassert_equal(r.src, PT_ID);
		zassert_ok(onrp_cvg_decode(&p.sdu[k], p.sdu_len - (size_t)k, &c));
		zassert_equal(c.si, si[i], "SI of %d", i);
		zassert_equal(c.offset, off[i]);
		zassert_equal(c.sn, 5, "one CVG number for the SDU");
		zassert_equal(feed(PT_ID, &s, i, 100 * i, &rx), i < 3 ? -EINPROGRESS : 0);
	}
	zassert_equal(s.len[0], 47);
	zassert_equal(s.len[3], 13 + 8 + 20);
	zassert_equal(rx.segs, 4);
	zassert_equal(rx.src, PT_ID);
	zassert_equal(rx.sn, 5);
	check_payload(&rx);
	zassert_equal(sink.stats.seg_in, 4);
	zassert_equal(sink.stats.in, 1);
}

ZTEST(net_seg, test_cut_downlink_and_fits)
{
	uint8_t pay[40] = {0}, out[64];
	struct onrp_net_rx rx;
	struct segs s;
	size_t taken;

	/* MCS2 down, 40 octets: 21 + 4 x 19 + 3. */
	cut(&sink, PT_ID, 40, 0, &s);
	zassert_equal(s.n, 6);
	for (int i = 0; i < s.n; i++) {
		zassert_equal(onrp_net_rx(&pt, SINK_ID, s.pdu[i], s.len[i], 0, &rx),
			      i < 5 ? -EINPROGRESS : 0);
	}
	check_payload(&rx);
	zassert_equal(rx.src, BACKEND);
	/* MCS1 up, 27 octets: 8 + 15 x 6 + 2. */
	cut(&pt, BACKEND, 27, 1, &s);
	zassert_equal(s.n, 17);
	/* Exactly fits: complete (SI 00), no offset. */
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 0, 0, pay, 28, 0, 47,
					 out, sizeof(out), &taken), 47);
	zassert_equal(out[17] >> 6, ONRP_CVG_SI_COMPLETE);
	zassert_equal(taken, 28);
	/* One octet more: first 28, last 1 (13 + 8 + 1). */
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 0, 0, pay, 29, 0, 47,
					 out, sizeof(out), &taken), 47);
	zassert_equal(out[17] >> 6, ONRP_CVG_SI_FIRST);
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 1, 0, pay, 29, 28, 47,
					 out, sizeof(out), &taken), 22);
	zassert_equal(out[17] >> 6, ONRP_CVG_SI_LAST);
	zassert_equal((out[19] << 8) | out[20], 28, "the offset");
	zassert_equal(taken, 1);
	/* An empty payload is a complete SDU of its own. */
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 0, 0, NULL, 0, 0, 47,
					 out, sizeof(out), &taken), 19);
	zassert_equal(taken, 0);
	/* No room for a single octet behind the headers; the buffer limits
	 * like the MAC SDU does. */
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 0, 0, pay, 29, 0, 19,
					 out, sizeof(out), &taken), -EMSGSIZE);
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 0, 0, pay, 29, 28, 21,
					 out, sizeof(out), &taken), -EMSGSIZE);
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 0, 0, pay, 29, 0, 13,
					 out, sizeof(out), &taken), -EMSGSIZE);
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 0, 0, pay, 29, 0, 47,
					 out, 20, &taken), 20);
	zassert_equal(taken, 1);
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 0, 0, pay, 29, 29, 47,
					 out, sizeof(out), &taken), -EINVAL);
}

ZTEST(net_seg, test_any_order_and_duplicates)
{
	struct onrp_net_rx rx;
	struct segs s;

	cut(&pt, BACKEND, 47, 9, &s);
	/* Backwards, with a duplicate in the middle (6.2.5: the sequence
	 * number and the offset again): delivered once, at the last missing
	 * one. */
	zassert_equal(feed(PT_ID, &s, 3, 0, &rx), -EINPROGRESS);
	zassert_equal(feed(PT_ID, &s, 2, 0, &rx), -EINPROGRESS);
	zassert_equal(feed(PT_ID, &s, 2, 0, &rx), -EALREADY, "duplicate");
	zassert_equal(feed(PT_ID, &s, 1, 0, &rx), -EINPROGRESS);
	zassert_ok(feed(PT_ID, &s, 0, 0, &rx));
	check_payload(&rx);
	zassert_equal(rx.segs, 4);
	zassert_equal(sink.stats.in, 1);
	zassert_equal(sink.stats.dup, 1);
	/* A segment of the delivered SDU once more (the DLC sent its last
	 * PDU again after a lost ACK): not a new reassembly. */
	zassert_equal(feed(PT_ID, &s, 3, 0, &rx), -EALREADY);
	zassert_equal(feed(PT_ID, &s, 0, 0, &rx), -EALREADY);
	zassert_equal(sink.stats.dup, 3);
	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		zassert_false(sink.rx[i].used);
	}
}

ZTEST(net_seg, test_lost_segment_discarded)
{
	struct onrp_net_rx rx;
	struct segs s;
	const uint32_t t = sink.cfg.rx_discard_ms;

	cut(&pt, BACKEND, 47, 3, &s);
	for (int i = 0; i < s.n; i++) {
		if (i != 2) {
			zassert_equal(feed(PT_ID, &s, i, 1000 * i, &rx), -EINPROGRESS);
		}
	}
	zassert_equal(sink.stats.discarded, 0);
	/* cvg.rx_discard_ms after the last new segment (the one at 3000 ms). */
	zassert_equal(feed(PT_ID, &s, 2, 3000 + t, &rx), -EINPROGRESS,
		      "late: a new, incomplete SDU");
	zassert_equal(sink.stats.discarded, 1);
	zassert_equal(sink.stats.in, 0);
	/* The other three again: complete with the late one. */
	zassert_equal(feed(PT_ID, &s, 0, 3000 + t + 10, &rx), -EINPROGRESS);
	zassert_equal(feed(PT_ID, &s, 1, 3000 + t + 10, &rx), -EINPROGRESS);
	zassert_ok(feed(PT_ID, &s, 3, 3000 + t + 10, &rx));
	check_payload(&rx);
}

ZTEST(net_seg, test_two_sources_interleaved)
{
	struct onrp_net b;
	struct onrp_net_rx rx;
	struct segs sa, sb;

	onrp_net_init(&b, PT_ID + 1, false, net_test_eps, NET_TEST_EPS, NULL);
	/* The same CVG sequence number from both: kept apart by the flow. */
	cut(&pt, BACKEND, 47, 7, &sa);
	cut(&b, BACKEND, 47, 7, &sb);
	for (int i = 0; i < sa.n; i++) {
		int ra = feed(PT_ID, &sa, i, 0, &rx);

		if (i == sa.n - 1) {
			zassert_ok(ra);
			zassert_equal(rx.src, PT_ID);
			check_payload(&rx);
		}

		int rb = feed(PT_ID + 1, &sb, i, 0, &rx);

		zassert_equal(rb, i == sb.n - 1 ? 0 : -EINPROGRESS);
	}
	zassert_equal(rx.src, PT_ID + 1);
	check_payload(&rx);
	zassert_equal(sink.stats.in, 2);
}

ZTEST(net_seg, test_no_buffer_too_long)
{
	struct onrp_net_rx rx;
	struct segs s;
	/* A last segment (SI 10, offset 254, 4 octets) whose end lies past
	 * ONRP_NET_SDU_MAX; routing header without Hop-count and Delay. */
	const uint8_t big[] = {0x20, 0x00, 0x00, 0x10, 0x12, 0x34, 0x56, 0x78, 0x02,
			       0x1C, 0x6E, 0x80, 0x01, 0x00, 0xFE, 'a',  'b',  'c',  'd'};

	BUILD_ASSERT(ONRP_NET_SDU_MAX == 256);
	/* Every buffer holds a first segment: the next SDU finds none. */
	for (uint16_t sn = 0; sn <= ONRP_NET_RX_BUFS; sn++) {
		cut(&pt, BACKEND, 47, sn, &s);
		zassert_equal(feed(PT_ID, &s, 0, 0, &rx),
			      sn < ONRP_NET_RX_BUFS ? -EINPROGRESS : -ENOBUFS, "SN %u", sn);
	}
	zassert_equal(sink.stats.discarded, 1);
	zassert_equal(onrp_net_rx(&sink, PT_ID, big, sizeof(big), 0, &rx), -EMSGSIZE);
	zassert_equal(sink.stats.too_long, 1);
}

/* A segment by hand, from PT_ID to the backend on the envelope endpoint:
 * DLC header (routed, complete, SN 0), routing header without Hop-count
 * and Delay, Data EP IE without a length: SI, CVG SN, offset, octets. */
#define SEG(si, sn, off, ...)                                                                      \
	{0x20, 0x00, 0x00, 0x10, 0x12, 0x34, 0x56, 0x78, 0x02, 0x1C, 0x6E, (si) << 6, (sn), 0x00,  \
	 (off), __VA_ARGS__}

/* Octets past the end the last segment gives do not stand in for octets
 * that never came: a message with a hole is not delivered. */
ZTEST(net_seg, test_hole_not_delivered)
{
	struct onrp_net_rx rx;
	const uint8_t past[] = SEG(ONRP_CVG_SI_MIDDLE, 9, 20, 'v', 'w', 'x', 'y', 'z');
	const uint8_t last[] = SEG(ONRP_CVG_SI_LAST, 9, 5, 'f', 'g', 'h', 'i', 'j');
	const uint8_t head[] = SEG(ONRP_CVG_SI_MIDDLE, 10, 0, 'a', 'b', 'c', 'd', 'e');
	const uint8_t tail[] = SEG(ONRP_CVG_SI_LAST, 10, 5, 'f', 'g', 'h', 'i', 'j');

	/* [20, 25), then the last segment [5, 10): ten octets came and the
	 * SDU is ten long, but [0, 5) is not among them. */
	zassert_equal(onrp_net_rx(&sink, PT_ID, past, sizeof(past), 0, &rx), -EINPROGRESS);
	zassert_equal(onrp_net_rx(&sink, PT_ID, last, sizeof(last), 0, &rx), -EBADMSG);
	zassert_equal(sink.stats.in, 0);
	/* Every octet there: delivered. */
	zassert_equal(onrp_net_rx(&sink, PT_ID, head, sizeof(head), 0, &rx), -EINPROGRESS);
	zassert_ok(onrp_net_rx(&sink, PT_ID, tail, sizeof(tail), 0, &rx));
	zassert_equal(rx.len, 10);
	zassert_mem_equal(rx.data, "abcdefghij", 10);
}

ZTEST_SUITE(net_seg, NULL, NULL, net_test_setup, NULL, NULL);
