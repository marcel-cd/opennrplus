// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The data service (onrp/net.h, 4.3a): the PDUs it forms (DLC service
 * type 1 + routing header + CVG, TS 103 636-5 5.2.8.2 / 5.2.8.3; the
 * application endpoint with a Data EP IE and sequence number, CoJP
 * transparent), the payload limits at today's allocation (MCS1, 2
 * subslots: 27 / 20 octets MAC SDU), what it delivers, what it drops and
 * counts. Segments: test_net_seg.c; duplicates: test_net_flow.c.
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
	uint8_t sdu[ONRP_NET_SDU_MAX];
	size_t taken;
	int k = onrp_net_sdu_build(n, dst, ep, sn, (const uint8_t *)payload, len, sdu, sizeof(sdu));

	if (k < 0) {
		return k;
	}
	k = onrp_net_segment(sdu, (size_t)k, 0, 0, true, cap, out, cap, &taken);
	return k;
}

/* "hello" up, SN 0: DLC 20 00 (type 1, routed, SI 00, SN 0) | routing
 * 00 10 + source | Data EP IE 02 1c 6e 00 00 | payload. */
const uint8_t net_hello_up[18] = {0x20, 0x00, 0x00, 0x10, 0x12, 0x34, 0x56, 0x78, 0x02,
				  0x1C, 0x6E, 0x00, 0x00, 'h',  'e',  'l',  'l',  'o'};

ZTEST(net, test_uplink_octets)
{
	uint8_t b[32];

	zassert_equal(net_test_pdu(&pt, BACKEND, ONRP_CVG_EP_APP, 0, "hello", 5, b, sizeof(b)),
		      (int)sizeof(net_hello_up));
	zassert_mem_equal(b, net_hello_up, sizeof(net_hello_up));
	/* CoJP: QoS 110 (impl. mapping), EP Mux IE + Data Transparent IE. */
	const uint8_t cojp[] = {0x20, 0x00, 0x0C, 0x10, 0x12, 0x34, 0x56,
				0x78, 0x00, 0x1C, 0x6F, 0x03, 'j'};

	zassert_equal(net_test_pdu(&pt, BACKEND, ONRP_CVG_EP_COJP, 99, "j", 1, b, sizeof(b)),
		      (int)sizeof(cojp));
	zassert_mem_equal(b, cojp, sizeof(cojp));
	zassert_equal(onrp_net_sdu_build(&pt, BACKEND, ONRP_CVG_EP_APP, 0, b, 5, b, 15), -ENOBUFS);
	zassert_equal(onrp_net_sdu_build(&pt, BACKEND, ONRP_CVG_EP_IPV6, 0, b, 1, b, sizeof(b)),
		      -ENOENT, "not served");
}

ZTEST(net, test_downlink_octets)
{
	/* Dest_Add 011 (source = backend, omitted), routing type 011, SN 5. */
	const uint8_t v[] = {0x20, 0x00, 0x00, 0x1B, 0x12, 0x34, 0x56, 0x78,
			     0x02, 0x1C, 0x6E, 0x00, 0x05, 'h',  'i'};
	uint8_t b[32];

	zassert_equal(net_test_pdu(&sink, PT_ID, ONRP_CVG_EP_APP, 5, "hi", 2, b, sizeof(b)),
		      (int)sizeof(v));
	zassert_mem_equal(b, v, sizeof(v));
	/* Who may send where: a PT only up, the sink only down to unicast. */
	zassert_equal(onrp_net_sdu_build(&pt, SINK_ID, ONRP_CVG_EP_APP, 0, b, 1, b, sizeof(b)),
		      -EINVAL);
	zassert_equal(onrp_net_sdu_build(&sink, BACKEND, ONRP_CVG_EP_APP, 0, b, 1, b, sizeof(b)),
		      -EINVAL);
	zassert_equal(onrp_net_sdu_build(&sink, 0, ONRP_CVG_EP_APP, 0, b, 1, b, sizeof(b)), -EINVAL);
	zassert_equal(onrp_net_sdu_build(&sink, 0xFFFFFFFF, ONRP_CVG_EP_APP, 0, b, 1, b, sizeof(b)),
		      -EINVAL);
}

ZTEST(net, test_payload_limits)
{
	struct onrp_net_cfg c;

	/* Routing 6 + Data EP IE 5 = 11 octets of SDU overhead either way;
	 * CoJP (EP Mux + Data Transparent) 10. */
	zassert_equal(onrp_net_overhead(&pt, BACKEND, ONRP_CVG_EP_APP), 11);
	zassert_equal(onrp_net_overhead(&sink, PT_ID, ONRP_CVG_EP_APP), 11);
	zassert_equal(onrp_net_overhead(&pt, BACKEND, ONRP_CVG_EP_COJP), 10);
	zassert_equal(onrp_net_overhead(&pt, PT_ID, ONRP_CVG_EP_APP), 0, "a PT cannot send down");
	zassert_equal(onrp_net_overhead(&pt, BACKEND, ONRP_CVG_EP_IPV6), 0, "not served");
	/* With segmentation: the reassembly buffer is the limit. */
	zassert_equal(onrp_net_payload_max(&pt, BACKEND, ONRP_CVG_EP_APP), 245);
	zassert_equal(onrp_net_payload_max(&sink, PT_ID, ONRP_CVG_EP_COJP), 246);
	/* In one PDU (+ DLC 2) at MCS1, 2 subslots: 27 octets up, 20 down. */
	zassert_equal(onrp_net_one_pdu_max(&pt, BACKEND, ONRP_CVG_EP_APP, 27), 14);
	zassert_equal(onrp_net_one_pdu_max(&sink, PT_ID, ONRP_CVG_EP_APP, 20), 7);
	zassert_equal(onrp_net_one_pdu_max(&pt, BACKEND, ONRP_CVG_EP_COJP, 27), 15);
	zassert_equal(onrp_net_one_pdu_max(&sink, PT_ID, ONRP_CVG_EP_COJP, 20), 8);
	zassert_equal(onrp_net_one_pdu_max(&pt, BACKEND, ONRP_CVG_EP_APP, 13), 0);
	/* routing.hop_count on: one octet more. */
	onrp_net_cfg_defaults(&c);
	zassert_false(c.hop_count);
	zassert_equal(c.rx_discard_ms, 180000);
	c.hop_count = true;
	onrp_net_cfg_set(&pt, &c);
	zassert_equal(onrp_net_overhead(&pt, BACKEND, ONRP_CVG_EP_APP), 12);
	zassert_equal(onrp_net_one_pdu_max(&pt, BACKEND, ONRP_CVG_EP_APP, 27), 13);
}

ZTEST(net, test_hop_count_option)
{
	const struct onrp_net_cfg c = {.hop_count = true, .rx_discard_ms = 1000};
	struct onrp_net_rx rx;
	uint8_t b[32];

	onrp_net_cfg_set(&pt, &c);
	zassert_equal(net_test_pdu(&pt, BACKEND, ONRP_CVG_EP_APP, 0, "x", 1, b, sizeof(b)), 15);
	zassert_equal(b[3], 0x50, "Hop-count/limit 01");
	zassert_equal(b[8], 1, "the originator's hop");
	zassert_ok(onrp_net_rx(&sink, PT_ID, b, 15, 0, &rx));
	zassert_equal(rx.route.hop_count, 1);
}

ZTEST(net, test_rx_at_sink)
{
	struct onrp_net_rx rx;

	zassert_ok(onrp_net_rx(&sink, PT_ID, net_hello_up, sizeof(net_hello_up), 0, &rx));
	zassert_equal(rx.peer, PT_ID);
	zassert_equal(rx.src, PT_ID);
	zassert_equal(rx.dst, BACKEND);
	zassert_equal(rx.ep, ONRP_CVG_EP_APP);
	zassert_true(rx.has_sn);
	zassert_equal(rx.sn, 0);
	zassert_equal(rx.segs, 1);
	zassert_equal(rx.len, 5);
	zassert_mem_equal(rx.data, "hello", 5);
	zassert_equal(sink.stats.in, 1);
	/* Before 4.5 a child speaks only for itself. */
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
	zassert_false(rx.has_sn);
	zassert_equal(rx.route.qos, ONRP_DLC_QOS_SIGNALLING);
	zassert_mem_equal(rx.data, "jr", 2);
	/* For another RD: not ours (no forwarding before 4.5). */
	n = net_test_pdu(&sink, PT_ID + 1, ONRP_CVG_EP_APP, 0, "x", 1, b, sizeof(b));
	zassert_equal(onrp_net_rx(&pt, SINK_ID, b, (size_t)n, 0, &rx), -EHOSTUNREACH);
	/* Service type 0 without a routing header (IE Type 0001): for the
	 * link's peer. */
	const uint8_t direct[] = {0x10, 0x00, 0x1C, 0x6E, 0x03, 'd'};

	zassert_ok(onrp_net_rx(&pt, SINK_ID, direct, sizeof(direct), 0, &rx));
	zassert_equal(rx.src, SINK_ID);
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

	zassert_equal(onrp_net_rx(&sink, PT_ID, ipv6, sizeof(ipv6), 0, &rx), -ENOENT);
	zassert_equal(rx.ep, ONRP_CVG_EP_IPV6);
	zassert_equal(onrp_net_rx(&sink, PT_ID, no_ep, sizeof(no_ep), 0, &rx), -ENOENT);
	zassert_equal(sink.stats.unknown_ep, 2);
	zassert_equal(onrp_net_rx(&sink, PT_ID, bad_route, sizeof(bad_route), 0, &rx), -EBADMSG);
	zassert_equal(onrp_net_rx(&sink, PT_ID, bad_dlc, sizeof(bad_dlc), 0, &rx), -EBADMSG);
	zassert_equal(onrp_net_rx(&sink, PT_ID, bad_cvg, sizeof(bad_cvg), 0, &rx), -EBADMSG);
	zassert_equal(onrp_net_rx(&sink, PT_ID, net_hello_up, 7, 0, &rx), -EMSGSIZE, "cut");
	zassert_equal(sink.stats.bad_hdr, 4);
	zassert_equal(sink.stats.in, 0);
}

ZTEST(net, test_text)
{
	struct onrp_net_rx rx;
	char line[200];

	zassert_ok(onrp_net_rx(&sink, PT_ID, net_hello_up, sizeof(net_hello_up), 0, &rx));
	rx.rssi_2 = -120;
	(void)onrp_net_rx_format(&rx, line, sizeof(line));
	zassert_str_equal(line, "from 0x12345678 on endpoint 0x1c6e (application) #0, 5 octets, "
				"RSSI -60 dBm: \"hello\"");
	rx.data = (const uint8_t *)"\x08\x01";
	rx.len = 2;
	rx.segs = 3;
	(void)onrp_net_rx_format(&rx, line, sizeof(line));
	zassert_not_null(strstr(line, "#0 in 3 segments, 2 octets, RSSI -60 dBm: 0801"), "%s",
			 line);
	(void)onrp_net_stats_format(&sink.stats, line, sizeof(line));
	zassert_str_equal(line, "DLC/CVG: in 1, out 0, segments out 0 / in 0, unknown endpoint 0, "
				"too long 0, bad header 0, not ours 0, duplicates 0, discarded 0, "
				"lost 0");
}

ZTEST_SUITE(net, NULL, NULL, net_test_setup, NULL, NULL);
