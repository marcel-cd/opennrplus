// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The data service (onrp/net.h): the PDUs it forms (DLC service
 * type 2 + routing header with Hop-count and Delay + one CVG Data EP IE
 * with a length; TS 103 636-5 5.2.3.1, 5.2.8.2 / 5.2.8.3, 6.3.5, set as
 * TS 103 874-2 clauses 8 and 9 set them), the payload limits at MCS1 and
 * MCS2 with 2 subslots (27 / 20 and 47 / 40 octets MAC SDU), what it
 * delivers, what it drops and counts. Segments: test_net_seg.c;
 * duplicates: test_net_flow.c.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "net_test.h"

struct onrp_net pt, sink;

void net_test_setup(void *f)
{
	ARG_UNUSED(f);
	onrp_net_init(&pt, PT_ID, false, net_test_eps, NET_TEST_EPS, NULL);
	onrp_net_init(&sink, SINK_ID, true, net_test_eps, NET_TEST_EPS, NULL);
}

int net_test_pdu(const struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t sn,
		 const char *payload, size_t len, uint8_t *out, size_t cap)
{
	size_t taken;
	int k = onrp_net_pdu_build(n, dst, ep, sn, 0, 0, (const uint8_t *)payload, len, 0, cap, out,
				   cap, &taken);

	return k > 0 && taken != len ? -EMSGSIZE : k;
}

/* "hello" up, SN 0: DLC 20 00 (types 1-3, routed, SI 00, SN 0) | routing
 * 01 50 (QoS 000, Delay 1; Hop-count 01, Dest_Add 010, type 000) + source
 * + Hop-count 1 + Delay 0 | Data EP IE 42 09 1c 6e 00 00 | payload. */
const uint8_t net_hello_up[24] = {0x20, 0x00, 0x01, 0x50, 0x12, 0x34, 0x56, 0x78,
				  0x01, 0x00, 0x00, 0x00, 0x00, 0x42, 0x09, 0x1C,
				  0x6E, 0x00, 0x00, 'h',  'e',  'l',  'l',  'o'};

ZTEST(net, test_uplink_octets)
{
	uint8_t b[32];
	size_t taken;

	zassert_equal(net_test_pdu(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, "hello", 5, b, sizeof(b)),
		      (int)sizeof(net_hello_up));
	zassert_mem_equal(b, net_hello_up, sizeof(net_hello_up));
	/* CoJP: QoS 110 (impl. mapping), the same Data EP IE, SN 99. */
	const uint8_t cojp[] = {0x20, 0x00, 0x0D, 0x50, 0x12, 0x34, 0x56, 0x78, 0x01, 0x00,
				0x00, 0x00, 0x00, 0x42, 0x05, 0x1C, 0x6F, 0x00, 0x63, 'j'};

	zassert_equal(net_test_pdu(&pt, BACKEND, ONRP_CVG_EP_COJP, 99, "j", 1, b, sizeof(b)),
		      (int)sizeof(cojp));
	zassert_mem_equal(b, cojp, sizeof(cojp));
	/* DLC SN 0x155 and a Delay of 0x01020304 µs. */
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 0x155, 0x01020304,
					 (const uint8_t *)"x", 1, 0, 47, b, sizeof(b), &taken), 20);
	zassert_equal(b[0], 0x21);
	zassert_equal(b[1], 0x55);
	zassert_mem_equal(&b[9], "\x01\x02\x03\x04", 4);
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_IPV6, 0, 0, 0, b, 1, 0, 47, b,
					 sizeof(b), &taken), -ENOENT, "not served");
}

ZTEST(net, test_downlink_octets)
{
	/* Dest_Add 011 (source = backend, omitted), routing type 011, SN 5. */
	const uint8_t v[] = {0x20, 0x00, 0x01, 0x5B, 0x12, 0x34, 0x56, 0x78, 0x01, 0x00, 0x00,
			     0x00, 0x00, 0x42, 0x06, 0x1C, 0x6E, 0x00, 0x05, 'h',  'i'};
	uint8_t b[32];

	zassert_equal(net_test_pdu(&sink, PT_ID, ONRP_CVG_EP_ENVELOPE, 5, "hi", 2, b, sizeof(b)),
		      (int)sizeof(v));
	zassert_mem_equal(b, v, sizeof(v));
	/* Who may send where: a PT only up, the sink only down to unicast. */
	zassert_equal(net_test_pdu(&pt, SINK_ID, ONRP_CVG_EP_ENVELOPE, 0, "x", 1, b, sizeof(b)), -EINVAL);
	zassert_equal(net_test_pdu(&sink, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, "x", 1, b, sizeof(b)),
		      -EINVAL);
	zassert_equal(net_test_pdu(&sink, 0, ONRP_CVG_EP_ENVELOPE, 0, "x", 1, b, sizeof(b)), -EINVAL);
	zassert_equal(net_test_pdu(&sink, 0xFFFFFFFF, ONRP_CVG_EP_ENVELOPE, 0, "x", 1, b, sizeof(b)),
		      -EINVAL);
}

ZTEST(net, test_payload_limits)
{
	struct onrp_net_cfg c;

	/* Routing 11 + Data EP IE 6 = 17 octets in front of a payload either
	 * way, on every endpoint; with the DLC header 19 (TS 103 874-2). */
	zassert_equal(onrp_net_overhead(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE), 17);
	zassert_equal(onrp_net_overhead(&sink, PT_ID, ONRP_CVG_EP_ENVELOPE), 17);
	zassert_equal(onrp_net_overhead(&pt, BACKEND, ONRP_CVG_EP_COJP), 17);
	zassert_equal(onrp_net_overhead(&pt, PT_ID, ONRP_CVG_EP_ENVELOPE), 0, "a PT cannot send down");
	zassert_equal(onrp_net_overhead(&pt, BACKEND, ONRP_CVG_EP_IPV6), 0, "not served");
	/* With segmentation: the reassembly buffer is the limit. */
	zassert_equal(onrp_net_payload_max(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE), ONRP_NET_SDU_MAX);
	zassert_equal(onrp_net_payload_max(&pt, PT_ID, ONRP_CVG_EP_ENVELOPE), 0);
	/* In one PDU at MCS1, 2 subslots (27 octets up, 20 down) ... */
	zassert_equal(onrp_net_one_pdu_max(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 27), 8);
	zassert_equal(onrp_net_one_pdu_max(&sink, PT_ID, ONRP_CVG_EP_ENVELOPE, 20), 1);
	/* ... and at MCS2 (47 / 40). */
	zassert_equal(onrp_net_one_pdu_max(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 47), 28);
	zassert_equal(onrp_net_one_pdu_max(&sink, PT_ID, ONRP_CVG_EP_COJP, 40), 21);
	zassert_equal(onrp_net_one_pdu_max(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 19), 0);
	/* A later segment has 2 less (the offset): at MCS1 down there is no
	 * room for one, so nothing longer than 1 octet goes down there. */
	zassert_equal(onrp_net_seg_max(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 47), 26);
	zassert_equal(onrp_net_seg_max(&sink, PT_ID, ONRP_CVG_EP_ENVELOPE, 40), 19);
	zassert_equal(onrp_net_seg_max(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 27), 6);
	zassert_equal(onrp_net_seg_max(&sink, PT_ID, ONRP_CVG_EP_ENVELOPE, 20), 0);
	zassert_equal(onrp_net_one_pdu_max(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 1000), ONRP_NET_SDU_MAX);
	/* The defaults; routing.hop_count and routing.delay off: 5 less. */
	onrp_net_cfg_defaults(&c);
	zassert_true(c.hop_count && c.delay);
	zassert_equal(c.tx_discard_ms, 60000);
	zassert_equal(c.rx_discard_ms, 180000);
	c.hop_count = c.delay = false;
	onrp_net_cfg_set(&pt, &c);
	zassert_equal(onrp_net_overhead(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE), 12);
	zassert_equal(onrp_net_one_pdu_max(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 27), 13);
}

ZTEST(net, test_routing_options)
{
	struct onrp_net_cfg c;
	struct onrp_net_rx rx;
	uint8_t b[32];
	size_t taken;

	/* As sent by default: the originator's hop, the Delay it was given. */
	zassert_equal(onrp_net_pdu_build(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 0, 0, 2500000,
					 (const uint8_t *)"x", 1, 0, 47, b, sizeof(b), &taken), 20);
	zassert_ok(onrp_net_rx(&sink, PT_ID, b, 20, 0, &rx));
	zassert_equal(rx.route.hops, ONRP_DLC_HOPS_COUNT);
	zassert_equal(rx.route.hop_count, 1);
	zassert_true(rx.route.has_delay);
	zassert_equal(rx.route.delay_us, 2500000);
	/* Both off: the 6-octet routing header. */
	onrp_net_cfg_defaults(&c);
	c.hop_count = c.delay = false;
	onrp_net_cfg_set(&pt, &c);
	zassert_equal(net_test_pdu(&pt, BACKEND, ONRP_CVG_EP_ENVELOPE, 1, "x", 1, b, sizeof(b)), 15);
	zassert_equal(b[2], 0x00);
	zassert_equal(b[3], 0x10);
	zassert_ok(onrp_net_rx(&sink, PT_ID, b, 15, 0, &rx));
	zassert_false(rx.route.has_delay);
}

ZTEST(net, test_rx_at_sink)
{
	struct onrp_net_rx rx;

	zassert_ok(onrp_net_rx(&sink, PT_ID, net_hello_up, sizeof(net_hello_up), 0, &rx));
	zassert_equal(rx.peer, PT_ID);
	zassert_equal(rx.src, PT_ID);
	zassert_equal(rx.dst, BACKEND);
	zassert_equal(rx.ep, ONRP_CVG_EP_ENVELOPE);
	zassert_true(rx.has_sn);
	zassert_equal(rx.sn, 0);
	zassert_equal(rx.segs, 1);
	zassert_equal(rx.len, 5);
	zassert_mem_equal(rx.data, "hello", 5);
	zassert_equal(sink.stats.in, 1);
	/* A child that does not route speaks only for itself. */
	zassert_equal(onrp_net_rx(&sink, 0x0BADBEEF, net_hello_up, sizeof(net_hello_up), 0, &rx),
		      -EHOSTUNREACH);
	zassert_equal(sink.stats.not_ours, 1);
	/* A PT does not take an uplink. */
	zassert_equal(onrp_net_rx(&pt, 0x99, net_hello_up, sizeof(net_hello_up), 0, &rx),
		      -EHOSTUNREACH);
}

ZTEST(net, test_rx_at_pt)
{
	struct onrp_net_rx rx;
	uint8_t b[32];
	int n = net_test_pdu(&sink, PT_ID, ONRP_CVG_EP_COJP, 0, "jr", 2, b, sizeof(b));

	zassert_ok(onrp_net_rx(&pt, SINK_ID, b, (size_t)n, 0, &rx));
	zassert_equal(rx.src, BACKEND);
	zassert_equal(rx.dst, PT_ID);
	zassert_equal(rx.ep, ONRP_CVG_EP_COJP);
	zassert_true(rx.has_sn, "every endpoint is numbered");
	zassert_equal(rx.route.qos, ONRP_DLC_QOS_SIGNALLING);
	zassert_mem_equal(rx.data, "jr", 2);
	/* For another RD: not ours (a node that does not route forwards nothing). */
	n = net_test_pdu(&sink, PT_ID + 1, ONRP_CVG_EP_ENVELOPE, 0, "x", 1, b, sizeof(b));
	zassert_equal(onrp_net_rx(&pt, SINK_ID, b, (size_t)n, 0, &rx), -EHOSTUNREACH);
	/* Service type 0 without a routing header (IE Type 0001) and the
	 * transparent CVG pair, as another implementation may send: for the
	 * link's peer, no number. */
	const uint8_t direct[] = {0x10, 0x00, 0x1C, 0x6E, 0x03, 'd'};

	zassert_ok(onrp_net_rx(&pt, SINK_ID, direct, sizeof(direct), 0, &rx));
	zassert_equal(rx.src, SINK_ID);
	zassert_false(rx.has_sn);
	zassert_equal(rx.len, 1);
	zassert_equal(pt.stats.in, 2);
	zassert_equal(pt.stats.not_ours, 1);
}

ZTEST(net, test_rx_dropped)
{
	struct onrp_net_rx rx;
	/* An endpoint not served (Data EP IE on 0x8002). */
	const uint8_t ipv6[] = {0x20, 0x00, 0x00, 0x10, 0x12, 0x34, 0x56,
				0x78, 0x02, 0x80, 0x02, 0,    0,    'm'};
	/* Routing header with a reserved routing type (001). */
	const uint8_t bad_route[] = {0x20, 0x00, 0x00, 0x11, 0, 0, 0, 1, 0x00, 0x1C, 0x6E, 0x03, 'x'};
	/* A reserved DLC IE Type (0111). */
	const uint8_t bad_dlc[] = {0x70, 0x00};
	/* CVG Ext 11 in the CVG PDU. */
	const uint8_t bad_cvg[] = {0x10, 0xC3, 'x'};
	/* A Data Transparent IE without endpoint. */
	const uint8_t no_ep[] = {0x10, 0x03, 'x'};
	/* A DLC segment (SI 01): service type 2 takes complete SDUs (5.2.3.2). */
	const uint8_t dlc_seg[] = {0x24, 0x00, 0x00, 0x10, 0x12, 0x34, 0x56,
				   0x78, 0x02, 0x1C, 0x6E, 0,    0,    'm'};

	zassert_equal(onrp_net_rx(&sink, PT_ID, ipv6, sizeof(ipv6), 0, &rx), -ENOENT);
	zassert_equal(rx.ep, ONRP_CVG_EP_IPV6);
	zassert_equal(onrp_net_rx(&sink, PT_ID, no_ep, sizeof(no_ep), 0, &rx), -ENOENT);
	zassert_equal(sink.stats.unknown_ep, 2);
	zassert_equal(onrp_net_rx(&sink, PT_ID, bad_route, sizeof(bad_route), 0, &rx), -EBADMSG);
	zassert_equal(onrp_net_rx(&sink, PT_ID, bad_dlc, sizeof(bad_dlc), 0, &rx), -EBADMSG);
	zassert_equal(onrp_net_rx(&sink, PT_ID, bad_cvg, sizeof(bad_cvg), 0, &rx), -EBADMSG);
	zassert_equal(onrp_net_rx(&sink, PT_ID, net_hello_up, 7, 0, &rx), -EMSGSIZE, "cut");
	zassert_equal(onrp_net_rx(&sink, PT_ID, dlc_seg, sizeof(dlc_seg), 0, &rx), -ENOTSUP);
	zassert_equal(sink.stats.bad_hdr, 5);
	zassert_equal(sink.stats.in, 0);
}

ZTEST(net, test_text)
{
	struct onrp_net_rx rx;
	char line[320];

	zassert_ok(onrp_net_rx(&sink, PT_ID, net_hello_up, sizeof(net_hello_up), 0, &rx));
	rx.rssi_2 = -120;
	(void)onrp_net_rx_format(&rx, line, sizeof(line));
	zassert_str_equal(line, "from 0x12345678 on endpoint 0x1c6e (OpenNR+ messages) #0, 5 octets, "
				"RSSI -60 dBm: \"hello\"");
	rx.data = (const uint8_t *)"\x08\x01";
	rx.len = 2;
	rx.segs = 3;
	(void)onrp_net_rx_format(&rx, line, sizeof(line));
	zassert_not_null(strstr(line, "#0 in 3 segments, 2 octets, RSSI -60 dBm: 0801"), "%s",
			 line);
	(void)onrp_net_stats_format(&sink.stats, line, sizeof(line));
	zassert_str_equal(line, "DLC/CVG: in 1, out 0, PDUs out 0 (+0 again), segments in 0, "
				"unknown endpoint 0, too long 0, bad header 0, not ours 0, "
				"duplicates 0, discarded 0, not join 0, expired 0, lost 0, "
				"one node's share full 0; "
				"relayed up 0, down 0, dropped 0; QoS 1: confirmed 0, sent again 0, "
				"asked 0, given up 0, feedback out 0, in 0");
}

ZTEST_SUITE(net, NULL, NULL, net_test_setup, NULL, NULL);
