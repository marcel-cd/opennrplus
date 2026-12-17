// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Whole MAC PDUs: builder and parser — TS 103 636-4 cl. 6.3.1, 5.8. */

#include "util.h"

/* Cluster Beacon PDU as the OpenNR+ FT sends it in plain text (cl. 5.8.2):
 * Beacon header, Cluster Beacon, RACH IE, RD capability short IE (CB_MC),
 * Access Token (Beacon Nonce). */
static const uint8_t beacon_pdu[] = {
	0x01, 0x12, 0x34, 0x56, 0x00, 0x00, 0x01, 0x01,  /* header type, Beacon header */
	0x49, 0x04, 0x07, 0x00, 0x66, 0x00,              /* Cluster Beacon, 4 octets */
	0x53, 0x07, 0x08, 0x02, 0x82, 0x91, 0x39, 0x0A, 0xFF, /* RACH IE */
	0xE2, 0x24,                                      /* RD capability short */
	0x5D, 0x04, 0xCA, 0xFE, 0xF0, 0x0D,              /* Access Token */
};

static void beacon_ies(struct onrp_mac_ie_val v[4])
{
	v[0] = ie_val(ONRP_MAC_IE_CLUSTER_BEACON);
	v[0].cb = (struct onrp_mac_cluster_beacon){.sfn = 7, .nb_period = 6, .cb_period = 6};
	v[1] = ie_val(ONRP_MAC_IE_RACH);
	v[1].rach = (struct onrp_mac_rach){
		.repeat = ONRP_MAC_REPEAT_FRAMES, .res = {2, true, 2}, .max_len_slots = true,
		.max_rach_length = 2, .cw_min_sig = 1, .response_window = 7, .cw_max_sig = 1,
		.repetition = 10, .validity = 0xFF,
	};
	v[2] = ie_val(ONRP_MAC_IE_RD_CAP_SHORT);
	v[2].rd_cap_short = (struct onrp_mac_rd_cap_short){.cb_mc = true, .harq_fb_delay = 2};
	v[3] = ie_val(ONRP_MAC_IE_ACCESS_TOKEN);
	v[3].access_token.nonce = 0xCAFEF00D;
}

ZTEST(mac_pdu, test_beacon_build)
{
	struct onrp_mac_hdr h = {
		.type = ONRP_MAC_HDR_BEACON, .nid_msb24 = 0x123456, .tx_addr = 0x101,
	};
	struct onrp_mac_ie_val v[4];
	struct onrp_mac_pdu_builder b;
	uint8_t buf[64];

	beacon_ies(v);
	zassert_ok(onrp_mac_pdu_begin(&b, buf, sizeof(buf), &h));
	for (int i = 0; i < 4; i++) {
		zassert_ok(onrp_mac_pdu_add(&b, &v[i]));
	}
	zassert_equal(onrp_mac_pdu_len(&b), sizeof(beacon_pdu));
	zassert_mem_equal(buf, beacon_pdu, sizeof(beacon_pdu));
}

ZTEST(mac_pdu, test_beacon_parse)
{
	struct onrp_mac_ie_val want[4], got;
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_hdr h;
	int i = 0;

	beacon_ies(want);
	zassert_equal(onrp_mac_pdu_parse(beacon_pdu, sizeof(beacon_pdu), &h, &it), 8);
	zassert_equal(h.type, ONRP_MAC_HDR_BEACON);
	zassert_equal(h.nid_msb24, 0x123456);
	zassert_equal(h.tx_addr, 0x101);
	while (onrp_mac_ie_next(&it, &ie) == 1) {
		zassert_true(i < 4);
		zassert_ok(onrp_mac_ie_parse(&ie, &got));
		zassert_mem_equal(&got, &want[i], sizeof(got), "IE %d", i);
		i++;
	}
	zassert_equal(i, 4);
}

ZTEST(mac_pdu, test_assoc_req_roundtrip)
{
	/* cl. 5.8.4: Association Request + RD Capability + Association
	 * Control (+ Access Token echoing the Beacon Nonce). */
	struct onrp_mac_hdr h = {
		.type = ONRP_MAC_HDR_UNICAST, .sn = 1, .rx_addr = 0x101, .tx_addr = 0x2002,
	};
	struct onrp_mac_ie_val v[4], got;
	struct onrp_mac_pdu_builder b;
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_hdr hr;
	uint8_t buf[64];
	int i = 0;

	v[0] = ie_val(ONRP_MAC_IE_ASSOC_REQ);
	v[0].assoc_req = (struct onrp_mac_assoc_req){
		.n_flows = 1, .harq_tx = {3, 9}, .harq_rx = {3, 9}, .flow_ids = {3},
	};
	v[1] = ie_val(ONRP_MAC_IE_RD_CAP);
	v[1].rd_cap = (struct onrp_mac_rd_cap){.release = 2, .scheduled = true,
						.mac_security = 1};
	v[2] = ie_val(ONRP_MAC_IE_ASSOC_CTRL);
	v[2].assoc_ctrl.cb_m = true;
	v[3] = ie_val(ONRP_MAC_IE_ACCESS_TOKEN);
	v[3].access_token.nonce = 0xCAFEF00D;

	zassert_ok(onrp_mac_pdu_begin(&b, buf, sizeof(buf), &h));
	for (int k = 0; k < 4; k++) {
		zassert_ok(onrp_mac_pdu_add(&b, &v[k]));
	}
	/* 11 + (2 + 5) + (2 + 7) + 2 + (2 + 4) */
	zassert_equal(onrp_mac_pdu_len(&b), 35);
	zassert_equal(onrp_mac_pdu_parse(buf, b.len, &hr, &it), 11);
	zassert_mem_equal(&hr, &h, sizeof(h));
	while (onrp_mac_ie_next(&it, &ie) == 1) {
		zassert_ok(onrp_mac_ie_parse(&ie, &got));
		zassert_mem_equal(&got, &v[i], sizeof(got), "IE %d", i);
		i++;
	}
	zassert_equal(i, 4);
}

ZTEST(mac_pdu, test_ack_with_time_corr)
{
	/* T2 ACK (doc/architecture.org): Header Type 1 + DATA header 2 +
	 * short escape IE 2 = 5 octets; a large correction takes the normal
	 * form (2 + 5). */
	const uint8_t ack[] = {0x00, 0x00, 0x05, 0xFE, 0xFD};
	const uint8_t big[] = {0x00, 0x00, 0x05, 0x7E, 0x05, 0x01, 0xFF, 0xFF, 0xF0, 0x00};
	struct onrp_mac_hdr h = {.type = ONRP_MAC_HDR_DATA, .sn = 5};
	struct onrp_mac_pdu_builder b;
	struct onrp_mac_ie_val got;
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	uint8_t buf[16];

	zassert_ok(onrp_mac_pdu_begin(&b, buf, sizeof(buf), &h));
	zassert_ok(onrp_mac_pdu_add_time_corr(&b, -3));
	zassert_equal(b.len, sizeof(ack));
	zassert_mem_equal(buf, ack, sizeof(ack));

	zassert_ok(onrp_mac_pdu_begin(&b, buf, sizeof(buf), &h));
	zassert_ok(onrp_mac_pdu_add_time_corr(&b, -4096));
	zassert_equal(b.len, sizeof(big));
	zassert_mem_equal(buf, big, sizeof(big));
	zassert_equal(onrp_mac_pdu_parse(buf, b.len, &h, &it), 3);
	zassert_equal(onrp_mac_ie_next(&it, &ie), 1);
	zassert_ok(onrp_mac_ie_parse(&ie, &got));
	zassert_equal(got.time_corr.ticks, -4096);
}

ZTEST(mac_pdu, test_sdu_and_padding)
{
	struct onrp_mac_hdr h = {.type = ONRP_MAC_HDR_DATA, .sn = 9};
	struct onrp_mac_pdu_builder b;
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	static uint8_t sdu[300];
	static uint8_t buf[400];

	memset(sdu, 0xA5, sizeof(sdu));
	zassert_ok(onrp_mac_pdu_begin(&b, buf, sizeof(buf), &h));
	zassert_ok(onrp_mac_pdu_add_sdu(&b, ONRP_MAC_IE_UP_FLOW1, sdu, sizeof(sdu)));
	zassert_equal(buf[3], 0x83); /* MAC_Ext 10, UP flow 1 */
	zassert_equal(buf[4], 0x01);
	zassert_equal(buf[5], 0x2C);
	zassert_ok(onrp_mac_pdu_add_padding(&b, 40));
	zassert_equal(b.len, 3 + 3 + 300 + 40);

	zassert_equal(onrp_mac_pdu_parse(buf, b.len, &h, &it), 3);
	zassert_equal(onrp_mac_ie_next(&it, &ie), 1);
	zassert_equal(ie.type, ONRP_MAC_IE_UP_FLOW1);
	zassert_equal(ie.len, 300);
	zassert_mem_equal(ie.payload, sdu, 300);
	zassert_equal(onrp_mac_ie_parse(&ie, &(struct onrp_mac_ie_val){0}), -ENOTSUP);
	zassert_equal(onrp_mac_ie_next(&it, &ie), 0); /* padding skipped */
}

ZTEST(mac_pdu, test_builder_errors)
{
	struct onrp_mac_hdr h = {.type = ONRP_MAC_HDR_DATA};
	struct onrp_mac_ie_val v = ie_val(ONRP_MAC_IE_ACCESS_TOKEN);
	struct onrp_mac_pdu_builder b;
	uint8_t buf[8];

	zassert_equal(onrp_mac_pdu_begin(&b, buf, 2, &h), -ENOBUFS);
	zassert_ok(onrp_mac_pdu_begin(&b, buf, sizeof(buf), &h));
	zassert_equal(onrp_mac_pdu_add(&b, &v), -ENOBUFS); /* 3 + 6 > 8 */
	zassert_equal(b.len, 3);                            /* unchanged */
	zassert_equal(onrp_mac_pdu_add_padding(&b, 6), -ENOBUFS);
	zassert_equal(b.len, 3);
	v = ie_val(ONRP_MAC_IE_NEIGHBOURING); /* no encoder */
	zassert_equal(onrp_mac_pdu_add(&b, &v), -EINVAL);
	zassert_equal(onrp_mac_pdu_add_sdu(&b, ONRP_MAC_IE_KEEP_ALIVE, NULL, 0), -EINVAL);
	zassert_equal(onrp_mac_pdu_add_sdu(&b, 0x07, NULL, 0), -EINVAL); /* reserved */
	zassert_ok(onrp_mac_pdu_add_padding(&b, 5));
	zassert_equal(b.len, 8);
}

ZTEST_SUITE(mac_pdu, NULL, NULL, NULL, NULL, NULL);
