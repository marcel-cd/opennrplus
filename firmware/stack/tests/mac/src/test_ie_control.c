// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Route Info, Association Control, Access Token, Joining Information,
 * Radio Device Status, Keep alive, Configuration Request, MAC Security Info and the OpenNR+
 * time correction — TS 103 636-4 cl. 6.4.3.x, 6.3.4. */

#include "util.h"

ZTEST(mac_ie_control, test_route_info)
{
	const uint8_t v[] = {0x11, 0x22, 0x33, 0x44, 0x03, 0x7F};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ROUTE_INFO);

	x.route_info = (struct onrp_mac_route_info){0x11223344, 3, 0x7F};
	check_ie(&x, v, sizeof(v));
	RX_ERR(ONRP_MAC_IE_ROUTE_INFO, -EBADMSG, 0, 0, 0, 0, 1, 1); /* sink 0 reserved */
}

ZTEST(mac_ie_control, test_load_info)
{
	/* Fig. 6.4.3.10-1: RD PT load present; no traffic figure; 4 allowed,
	 * 1 of them in FT mode (25 % = 0x40), 3 in PT mode (75 % = 0xBF). */
	const uint8_t v[] = {0x04, 0x00, 0x04, 0x40, 0xBF};
	/* All fields, a 16 bit maximum of 300. */
	const uint8_t all[] = {0x0F, 0x80, 0x01, 0x2C, 0x10, 0x20, 0x30, 0xF0, 0x0F};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_LOAD_INFO);

	x.load_info.max_assoc = 4;
	x.load_info.ft_share = onrp_mac_load_share(1, 4);
	x.load_info.has_pt = true;
	x.load_info.pt_share = onrp_mac_load_share(3, 4);
	check_ie(&x, v, sizeof(v));
	zassert_equal(onrp_mac_load_count(0x40, 4) + onrp_mac_load_count(0xBF, 4), 4);
	x.load_info = (struct onrp_mac_load_info){.traffic = 0x80, .max_assoc = 300,
						  .ft_share = 0x10, .has_pt = true,
						  .has_rach = true, .has_channel = true,
						  .pt_share = 0x20, .rach = 0x30, .free = 0xF0,
						  .busy = 0x0F};
	check_ie(&x, all, sizeof(all));
	/* A count comes back exactly up to a maximum of 255. */
	for (unsigned int max = 1; max <= 255; max++) {
		for (unsigned int n = 0; n <= max; n++) {
			zassert_equal(onrp_mac_load_count(onrp_mac_load_share(n, max), max), n);
		}
	}
}

ZTEST(mac_ie_control, test_assoc_ctrl)
{
	/* OpenNR+: CB_M 1, DLdataReception 0 ms, ULPeriod 10 s (code 0). */
	const uint8_t v[] = {0x80};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ASSOC_CTRL);
	uint8_t buf[2];

	x.assoc_ctrl.cb_m = true;
	check_ie(&x, v, sizeof(v));
	x.assoc_ctrl = (struct onrp_mac_assoc_ctrl){false, 5, 11}; /* 80 ms, 48 h */
	check_ie(&x, (const uint8_t[]){0x5B}, 1);
	RX_ERR(ONRP_MAC_IE_ASSOC_CTRL, -EBADMSG, 0x60); /* DLdataReception 110 */
	RX_ERR(ONRP_MAC_IE_ASSOC_CTRL, -EBADMSG, 0x0C); /* ULPeriod 1100 */
	x.assoc_ctrl.ul_period = 12;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_ie_control, test_access_token)
{
	const uint8_t v[] = {0xDE, 0xAD, 0xBE, 0xEF};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ACCESS_TOKEN);

	x.access_token.nonce = 0xDEADBEEF;
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_ie_control, test_joining_info)
{
	/* Number of EPs 00 = one, the CoJP endpoint (J1). */
	const uint8_t v[] = {0x00, 0x1C, 0x6F};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_JOINING_INFO);
	uint8_t buf[12];

	x.joining_info = (struct onrp_mac_joining_info){1, {0x1C6F}};
	check_ie(&x, v, sizeof(v));
	x.joining_info = (struct onrp_mac_joining_info){4, {0x8002, 0x8004, 0x1C6F, 0x0001}};
	check_ie(&x, (const uint8_t[]){0x03, 0x80, 0x02, 0x80, 0x04, 0x1C, 0x6F, 0x00, 0x01}, 9);
	/* The reserved bits are ignored (6.4.1). */
	x.joining_info = (struct onrp_mac_joining_info){1, {0x1C6F}};
	check_rx(ONRP_MAC_IE_JOINING_INFO, (const uint8_t[]){0xFC, 0x1C, 0x6F}, 3, &x);
	RX_ERR(ONRP_MAC_IE_JOINING_INFO, -EMSGSIZE, 0x01, 0x1C, 0x6F); /* two EPs, one there */
	x.joining_info.n_ep = 0;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.joining_info.n_ep = 5;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_ie_control, test_rd_status)
{
	/* Reserved, Association, Status flag 10 (normal), Duration unknown. */
	const uint8_t v[] = {0x6B};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RD_STATUS);
	uint8_t buf[2];

	x.rd_status = (struct onrp_mac_rd_status){true, ONRP_MAC_RD_STATUS_NORMAL, 11};
	check_ie(&x, v, sizeof(v));
	x.rd_status = (struct onrp_mac_rd_status){false, ONRP_MAC_RD_STATUS_MEMORY_FULL, 0};
	check_ie(&x, (const uint8_t[]){0x10}, 1);
	check_rx(ONRP_MAC_IE_RD_STATUS, (const uint8_t[]){0x90}, 1, &x); /* reserved bit */
	RX_ERR(ONRP_MAC_IE_RD_STATUS, -EBADMSG, 0x00); /* status 00 */
	RX_ERR(ONRP_MAC_IE_RD_STATUS, -EBADMSG, 0x30); /* status 11 */
	RX_ERR(ONRP_MAC_IE_RD_STATUS, -EBADMSG, 0x1C); /* duration 1100 */
	x.rd_status.status = 0;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_ie_control, test_zero_length)
{
	/* cl. 6.4.3.11, 6.4.3.14 and the Security Info "payload length 0"
	 * option: no payload. */
	const uint8_t none[1] = {0};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_KEEP_ALIVE);

	check_ie(&x, none, 0);
	x = ie_val(ONRP_MAC_IE_CONFIG_REQ);
	check_ie(&x, none, 0);
	x = ie_val(ONRP_MAC_IE_SEC_INFO_SHORT);
	check_ie(&x, none, 0);
}

ZTEST(mac_ie_control, test_sec_info)
{
	/* Version 00, Key Index 2, IV type 0001 (resync); HPC. */
	const uint8_t v[] = {0x21, 0x01, 0x02, 0x03, 0x04};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_SEC_INFO);
	uint8_t buf[8];

	x.sec_info = (struct onrp_mac_sec_info){0, 2, ONRP_MAC_IV_RESYNC_HPC, 0x01020304};
	check_ie(&x, v, sizeof(v));
	RX_ERR(ONRP_MAC_IE_SEC_INFO, -EBADMSG, 0x40, 0, 0, 0, 0); /* Version 01 */
	RX_ERR(ONRP_MAC_IE_SEC_INFO, -EBADMSG, 0x03, 0, 0, 0, 0); /* IV type 0011 */
	x.sec_info.iv_type = 3;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_ie_control, test_time_corr)
{
	/* OpenNR+ proprietary IE (impl.): short int8; normal sub-type 0x01 +
	 * int32 big endian. */
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_SHORT1_ESCAPE);
	uint8_t buf[8];

	x.time_corr.ticks = -3;
	check_ie(&x, (const uint8_t[]){0xFD}, 1);
	x.time_corr.ticks = 128; /* does not fit the short form */
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);

	x = ie_val(ONRP_MAC_IE_ESCAPE);
	x.time_corr.ticks = 100000;
	check_ie(&x, (const uint8_t[]){0x01, 0x00, 0x01, 0x86, 0xA0}, 5);
	x.time_corr.ticks = -1;
	check_ie(&x, (const uint8_t[]){0x01, 0xFF, 0xFF, 0xFF, 0xFF}, 5);
	/* Another vendor's proprietary IE: not ours to interpret. */
	RX_ERR(ONRP_MAC_IE_ESCAPE, -ENOTSUP, 0x55, 0, 0, 0, 0);
}

ZTEST(mac_ie_control, test_time_corr_ref)
{
	/* The tagged form (impl.): sub-type 0x02, RV (2) | joining (2) | SN
	 * (12), int16 big endian. */
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ESCAPE);
	struct onrp_mac_pdu_builder b;
	struct onrp_mac_ie_val got;
	uint8_t buf[16];

	x.time_corr = (struct onrp_mac_time_corr){.ticks = -300, .has_ref = true,
						  .ref_sn = 0xABC, .ref_rv = 2};
	check_ie(&x, (const uint8_t[]){0x02, 0x8A, 0xBC, 0xFE, 0xD4}, 5);
	x.time_corr.ticks = 40000; /* does not fit int16 */
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.time_corr = (struct onrp_mac_time_corr){.has_ref = true, .ref_sn = 0x1000};
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	/* Joining 3 is reserved: ignored, not said. */
	zassert_equal(onrp_mac_ie_payload_decode(ONRP_MAC_IE_ESCAPE,
						 (const uint8_t[]){0x02, 0x7F, 0xFF, 0x00, 0x05}, 5,
						 &got), 5);
	zassert_true(got.time_corr.has_ref);
	zassert_equal(got.time_corr.ref_rv, 1);
	zassert_equal(got.time_corr.ref_sn, 0xFFF);
	zassert_equal(got.time_corr.ticks, 5);
	zassert_equal(got.time_corr.joining, ONRP_MAC_JOINING_NOT_SAID);
	RX_ERR(ONRP_MAC_IE_ESCAPE, -EMSGSIZE, 0x02, 0x00, 0x01, 0x00);

	/* The builder clamps to int16 and uses MAC_Ext 01: 7E 05 + payload. */
	zassert_ok(onrp_mac_pdu_begin(&b, buf, sizeof(buf),
				      &(struct onrp_mac_hdr){.type = ONRP_MAC_HDR_DATA}));
	zassert_ok(onrp_mac_pdu_add_time_corr_ref(&b, 7, 3, ONRP_MAC_JOINING_NOT_SAID, -100000));
	zassert_equal(b.len, 3 + 7);
	zassert_mem_equal(&buf[3], ((const uint8_t[]){0x7E, 0x05, 0x02, 0xC0, 0x07, 0x80, 0x00}),
			  7);
}

ZTEST(mac_ie_control, test_time_corr_joining)
{
	/* Bits 2-3 of the tag (impl., J2): 0 not said, 1 closed, 2 open. */
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ESCAPE);
	uint8_t buf[16];

	x.time_corr = (struct onrp_mac_time_corr){.ticks = 5, .has_ref = true, .ref_sn = 0xABC,
						  .ref_rv = 2,
						  .joining = ONRP_MAC_JOINING_CLOSED};
	check_ie(&x, (const uint8_t[]){0x02, 0x9A, 0xBC, 0x00, 0x05}, 5);
	x.time_corr.joining = ONRP_MAC_JOINING_OPEN;
	check_ie(&x, (const uint8_t[]){0x02, 0xAA, 0xBC, 0x00, 0x05}, 5);
	x.time_corr.joining = 3; /* reserved */
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_ie_control, test_airtime)
{
	/* (impl.) Sub-type 0x03, Always listen (1) | res (3) |
	 * Length (4), Listen every (8); the network's MCS (C2): res (4) | MCS (4). */
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ESCAPE);
	struct onrp_mac_ie_val got;
	uint8_t buf[8];

	x.prop = ONRP_MAC_PROP_AIRTIME;
	x.airtime = (struct onrp_mac_airtime_ie){.length = 5, .listen_every = 4,
						 .always_listen = true, .mcs = 3};
	check_ie(&x, (const uint8_t[]){0x03, 0x85, 0x04, 0x03}, 4);
	x.airtime.always_listen = false;
	x.airtime.length = 2;
	x.airtime.mcs = 1;
	check_ie(&x, (const uint8_t[]){0x03, 0x02, 0x04, 0x01}, 4);
	x.airtime.mcs = 12;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.airtime.mcs = 1;
	x.airtime.listen_every = 0;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.airtime = (struct onrp_mac_airtime_ie){.length = 16, .listen_every = 1};
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	/* Reserved bits ignored; the time correction is still prop 0. */
	zassert_equal(onrp_mac_ie_payload_decode(ONRP_MAC_IE_ESCAPE,
						 (const uint8_t[]){0x03, 0x73, 0x02, 0xF3}, 4, &got),
		      4);
	zassert_equal(got.prop, ONRP_MAC_PROP_AIRTIME);
	zassert_true(!got.airtime.always_listen && got.airtime.length == 3 &&
		     got.airtime.listen_every == 2 && got.airtime.mcs == 3);
	zassert_equal(onrp_mac_ie_payload_decode(ONRP_MAC_IE_ESCAPE,
						 (const uint8_t[]){0x01, 0, 0, 0, 9}, 5, &got), 5);
	zassert_equal(got.prop, 0);
	zassert_equal(got.time_corr.ticks, 9);
}

ZTEST_SUITE(mac_ie_control, NULL, NULL, NULL, NULL, NULL);
