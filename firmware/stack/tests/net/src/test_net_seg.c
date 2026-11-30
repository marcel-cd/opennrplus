// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * DLC service type 1 segmentation and reassembly (TS 103 636-5 5.2.4,
 * 5.2.5, 5.2.7.3; net_seg.c): where the segments cut at the MAC SDU sizes
 * of MCS1 (27 up, 20 down), the SI and offsets, any order, duplicates,
 * a lost segment discarded by the timer, two links interleaved, no
 * buffer, too long.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "net_test.h"

#define MAX_SEGS 20

struct segs {
	int n;
	uint8_t pdu[MAX_SEGS][32];
	size_t len[MAX_SEGS];
};

/* A 100-octet application payload from `n` cut for `mac_max`; *sdu_len:
 * the SDU (111 octets: routing 6, CVG 5). */
static void cut(const struct onrp_net *n, size_t mac_max, uint16_t dlc_sn, struct segs *s,
		size_t *sdu_len)
{
	uint8_t payload[100], sdu[ONRP_NET_SDU_MAX];
	size_t off = 0, taken;
	int k;

	for (size_t i = 0; i < sizeof(payload); i++) {
		payload[i] = (uint8_t)(i + 1U);
	}
	k = onrp_net_sdu_build(n, BACKEND, ONRP_CVG_EP_APP, 0, payload, sizeof(payload), sdu,
			       sizeof(sdu));
	zassert_equal(k, 111);
	*sdu_len = (size_t)k;
	s->n = 0;
	while (off < (size_t)k) {
		zassert_true(s->n < MAX_SEGS);
		int l = onrp_net_segment(sdu, (size_t)k, off, dlc_sn, true, mac_max, s->pdu[s->n],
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
	size_t len;
	/* 111 = 25 + 23 + 23 + 23 + 17: first (2-octet header), 3 middle and
	 * the last (4-octet header with the offset). */
	const uint8_t si[] = {ONRP_DLC_SI_FIRST, ONRP_DLC_SI_MIDDLE, ONRP_DLC_SI_MIDDLE,
			      ONRP_DLC_SI_MIDDLE, ONRP_DLC_SI_LAST};
	const uint16_t off[] = {0, 25, 48, 71, 94};

	cut(&pt, 27, 5, &s, &len);
	zassert_equal(s.n, 5);
	for (int i = 0; i < s.n; i++) {
		zassert_ok(onrp_dlc_pdu_decode(s.pdu[i], s.len[i], &p));
		zassert_equal(p.si, si[i], "SI of %d", i);
		zassert_equal(p.offset, off[i]);
		zassert_equal(p.sn, 5);
		zassert_true(p.routed, "the SDU has the routing header");
		zassert_equal(feed(PT_ID, &s, i, 100 * i, &rx), i < 4 ? -EINPROGRESS : 0);
	}
	zassert_equal(s.len[4], 21);
	zassert_equal(rx.segs, 5);
	zassert_equal(rx.src, PT_ID);
	check_payload(&rx);
	zassert_equal(sink.stats.seg_in, 5);
	zassert_equal(sink.stats.in, 1);
}

ZTEST(net_seg, test_cut_downlink_and_fits)
{
	uint8_t sdu[40] = {0}, out[32];
	struct segs s;
	size_t len, taken;

	/* 20 octets down: 18 + 5 x 16 + 13. */
	cut(&pt, 20, 0, &s, &len);
	zassert_equal(s.n, 7);
	/* Exactly fits with the 2-octet header: complete (SI 00). */
	zassert_equal(onrp_net_segment(sdu, 25, 0, 1, true, 27, out, sizeof(out), &taken), 27);
	zassert_equal(out[0] >> 2 & 3, ONRP_DLC_SI_COMPLETE);
	zassert_equal(taken, 25);
	/* One octet more: first 25, last 1 (+4). */
	zassert_equal(onrp_net_segment(sdu, 26, 0, 1, true, 27, out, sizeof(out), &taken), 27);
	zassert_equal(out[0] >> 2 & 3, ONRP_DLC_SI_FIRST);
	zassert_equal(onrp_net_segment(sdu, 26, 25, 1, true, 27, out, sizeof(out), &taken), 5);
	zassert_equal(out[0] >> 2 & 3, ONRP_DLC_SI_LAST);
	zassert_equal(taken, 1);
	/* No room for a single octet after the header. */
	zassert_equal(onrp_net_segment(sdu, 26, 0, 1, true, 2, out, sizeof(out), &taken), -EMSGSIZE);
	zassert_equal(onrp_net_segment(sdu, 26, 9, 1, true, 4, out, sizeof(out), &taken), -EMSGSIZE);
	zassert_equal(onrp_net_segment(sdu, 26, 26, 1, true, 27, out, sizeof(out), &taken), -EINVAL);
	zassert_equal(onrp_net_segment(sdu, 26, 0, 1, true, 27, out, 26, &taken), -ENOBUFS);
}

ZTEST(net_seg, test_any_order_and_duplicates)
{
	struct onrp_net_rx rx;
	struct segs s;
	size_t len;

	cut(&pt, 27, 9, &s, &len);
	/* Backwards, with a duplicate in the middle: delivered once, at the
	 * last missing one. */
	zassert_equal(feed(PT_ID, &s, 4, 0, &rx), -EINPROGRESS);
	zassert_equal(feed(PT_ID, &s, 3, 0, &rx), -EINPROGRESS);
	zassert_equal(feed(PT_ID, &s, 3, 0, &rx), -EINPROGRESS, "duplicate");
	zassert_equal(feed(PT_ID, &s, 2, 0, &rx), -EINPROGRESS);
	zassert_equal(feed(PT_ID, &s, 1, 0, &rx), -EINPROGRESS);
	zassert_ok(feed(PT_ID, &s, 0, 0, &rx));
	check_payload(&rx);
	zassert_equal(rx.segs, 6, "the duplicate counted");
	zassert_equal(sink.stats.in, 1);
}

ZTEST(net_seg, test_lost_segment_discarded)
{
	struct onrp_net_rx rx;
	struct segs s;
	size_t len;
	const uint32_t t = sink.cfg.rx_discard_ms;

	cut(&pt, 27, 3, &s, &len);
	for (int i = 0; i < s.n; i++) {
		if (i != 2) {
			zassert_equal(feed(PT_ID, &s, i, 1000 * i, &rx), -EINPROGRESS);
		}
	}
	zassert_equal(sink.stats.discarded, 0);
	/* 5.2.7.3: dlc.rx_discard_ms after the first segment, not the last. */
	zassert_equal(feed(PT_ID, &s, 2, t, &rx), -EINPROGRESS, "late: a new, incomplete SDU");
	zassert_equal(sink.stats.discarded, 1);
	zassert_equal(sink.stats.in, 0);
	/* The same SDU sent again in full: delivered. */
	for (int i = 0; i < s.n; i++) {
		zassert_equal(feed(PT_ID, &s, i, t + 10, &rx), i < 4 ? -EINPROGRESS : 0, "%d", i);
	}
	check_payload(&rx);
}

ZTEST(net_seg, test_two_links_interleaved)
{
	struct onrp_net b;
	struct onrp_net_rx rx;
	struct segs sa, sb;
	size_t len;

	onrp_net_init(&b, PT_ID + 1, false, net_test_eps, NET_TEST_EPS, NULL);
	/* The same DLC sequence number on both links: kept apart by link. */
	cut(&pt, 27, 7, &sa, &len);
	cut(&b, 27, 7, &sb, &len);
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
	size_t len;
	/* A last segment whose end lies past ONRP_NET_SDU_MAX. */
	uint8_t big[8] = {0x28, 0x01, 0x00, 0xFE, 'a', 'b', 'c', 'd'};

	/* Every buffer holds a first segment: the next SDU finds none. */
	for (uint16_t sn = 0; sn <= ONRP_NET_RX_BUFS; sn++) {
		cut(&pt, 27, sn, &s, &len);
		zassert_equal(feed(PT_ID, &s, 0, 0, &rx),
			      sn < ONRP_NET_RX_BUFS ? -EINPROGRESS : -ENOBUFS, "SN %u", sn);
	}
	zassert_equal(sink.stats.discarded, 1);
	zassert_equal(onrp_net_rx(&sink, PT_ID, big, sizeof(big), 0, &rx), -EMSGSIZE);
	zassert_equal(sink.stats.too_long, 1);
}

ZTEST_SUITE(net_seg, NULL, NULL, net_test_setup, NULL, NULL);
