// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* Resource Allocation / Random Access Resource IEs — TS 103 636-4
 * cl. 6.4.3.3, 6.4.3.4. */

#include "util.h"

ZTEST(mac_ie_resource, test_alloc_onrp)
{
	/* R1 allocation: DL + UL (11), repeat every Repetition frames (001),
	 * SFN, RLF; DL subslot 6 / 2 subslots, UL subslot 10 / 2; every 250
	 * frames, permanent; from SFN 0x10; failure timer 3000 ms (1001). */
	const uint8_t v[] = {0xC3, 0x40, 0x06, 0x02, 0x0A, 0x02, 0xFA, 0xFF, 0x10, 0x09};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RES_ALLOC);

	x.res_alloc = (struct onrp_mac_res_alloc){
		.alloc_type = ONRP_MAC_ALLOC_DL_UL, .repeat = ONRP_MAC_REPEAT_FRAMES,
		.sfn = true, .rlf = true, .res = {{6, false, 2}, {10, false, 2}},
		.repetition = 250, .validity = 0xFF, .sfn_value = 0x10,
		.sched_res_failure = 9,
	};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_ie_resource, test_alloc_all_fields)
{
	/* UL (10), Add, ID, Repeat 100, SFN; Channel, RLF; subslot 255, 127
	 * slots; Short RD ID 0x1234; Repetition 1, Validity 5; SFN 0xAA;
	 * channel 0x1ABC; timer 20 ms (0010). */
	const uint8_t v[] = {0xB9, 0xC0, 0xFF, 0xFF, 0x12, 0x34, 0x01, 0x05,
			     0xAA, 0x1A, 0xBC, 0x02};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RES_ALLOC);

	x.res_alloc = (struct onrp_mac_res_alloc){
		.alloc_type = ONRP_MAC_ALLOC_UL, .add = true, .id = true,
		.repeat = ONRP_MAC_REPEAT_SUBSLOTS_GROUP, .sfn = true, .channel = true,
		.rlf = true, .res = {{255, true, 127}}, .short_id = 0x1234, .repetition = 1,
		.validity = 5, .sfn_value = 0xAA, .channel_no = 0x1ABC, .sched_res_failure = 2,
	};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_ie_resource, test_alloc_window)
{
	/* The broadcast window (plan 7.1b, R2): DL (01), Add 1, Repeat 001
	 * with Repetition 1 (every frame), SFN; DL part subslot 30, 4
	 * subslots; permanent; from SFN 0x2A. */
	const uint8_t v[] = {0x63, 0x00, 0x1E, 0x04, 0x01, 0xFF, 0x2A};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RES_ALLOC);

	x.res_alloc = (struct onrp_mac_res_alloc){
		.alloc_type = ONRP_MAC_ALLOC_DL, .add = true, .repeat = ONRP_MAC_REPEAT_FRAMES,
		.sfn = true, .res = {{30, false, 4}}, .repetition = 1, .validity = 0xFF,
		.sfn_value = 0x2A,
	};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_ie_resource, test_alloc_single_dl)
{
	const uint8_t v[] = {0x40, 0x00, 0x20, 0x81}; /* DL, subslot 32, 1 slot */
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RES_ALLOC);

	x.res_alloc.alloc_type = ONRP_MAC_ALLOC_DL;
	x.res_alloc.res[0] = (struct onrp_mac_resource){32, true, 1};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_ie_resource, test_alloc_release_all)
{
	/* Type 00: one octet; other bitmap bits are ignored. */
	const uint8_t v[] = {0x00};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RES_ALLOC);

	check_ie(&x, v, sizeof(v));
	check_rx(ONRP_MAC_IE_RES_ALLOC, (const uint8_t[]){0x3F}, 1, &x);
}

ZTEST(mac_ie_resource, test_alloc_reject)
{
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RES_ALLOC);
	uint8_t buf[16];

	RX_ERR(ONRP_MAC_IE_RES_ALLOC, -EBADMSG, 0x4A, 0, 0, 1, 1, 1); /* Repeat 101 */
	RX_ERR(ONRP_MAC_IE_RES_ALLOC, -EBADMSG, 0x42, 0, 0, 1, 0, 5); /* Repetition 0 */
	RX_ERR(ONRP_MAC_IE_RES_ALLOC, -EBADMSG, 0x40, 0x40, 0, 1, 0x00); /* timer 0000 */
	RX_ERR(ONRP_MAC_IE_RES_ALLOC, -EBADMSG, 0x40, 0x40, 0, 1, 0x0C); /* timer 1100 */
	RX_ERR(ONRP_MAC_IE_RES_ALLOC, -EBADMSG, 0x50, 0, 0, 1, 0xFF, 0xFF); /* ID broadcast */
	RX_ERR(ONRP_MAC_IE_RES_ALLOC, -EMSGSIZE, 0xC0, 0x00, 0, 1, 2); /* DL+UL, short */

	x.res_alloc.alloc_type = ONRP_MAC_ALLOC_UL;
	x.res_alloc.repeat = ONRP_MAC_REPEAT_FRAMES; /* Repetition 0 */
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.res_alloc.repeat = 5;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.res_alloc.repeat = 0;
	x.res_alloc.res[0].length = 128;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.res_alloc.res[0].length = 1;
	x.res_alloc.id = true; /* Short RD ID 0 reserved */
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_ie_resource, test_rach_onrp)
{
	/* doc/stack/mac.org: every 10 frames (Repeat 01), subslot 2, 2 slots;
	 * MAX length 2 slots; CWmin_sig 1, CWmax_sig 1; DECT_Delay 0,
	 * response window 8 subslots (7); Validity permanent. */
	const uint8_t v[] = {0x08, 0x02, 0x82, 0x91, 0x39, 0x0A, 0xFF};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RACH);

	x.rach = (struct onrp_mac_rach){
		.repeat = ONRP_MAC_REPEAT_FRAMES, .res = {2, true, 2}, .max_len_slots = true,
		.max_rach_length = 2, .cw_min_sig = 1, .response_window = 7, .cw_max_sig = 1,
		.repetition = 10, .validity = 0xFF,
	};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_ie_resource, test_rach_all_fields)
{
	/* Repeat 10, SFN, Channel, Chan_2; subslot 0x30, 127 subslots; MAX
	 * 15 subslots, CWmin 7; DECT_Delay, window 15, CWmax 7; Repetition
	 * 1, Validity 2; SFN 3; channel 1; Channel_2 0x1FFF. */
	const uint8_t v[] = {0x17, 0x30, 0x7F, 0x7F, 0xFF, 0x01, 0x02, 0x03,
			     0x00, 0x01, 0x1F, 0xFF};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RACH);

	x.rach = (struct onrp_mac_rach){
		.repeat = ONRP_MAC_REPEAT_SUBSLOTS, .sfn = true, .channel = true, .chan2 = true,
		.res = {0x30, false, 127}, .max_rach_length = 15, .cw_min_sig = 7,
		.dect_delay = true, .response_window = 15, .cw_max_sig = 7, .repetition = 1,
		.validity = 2, .sfn_value = 3, .channel_no = 1, .channel2_no = 0x1FFF,
	};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_ie_resource, test_rach_reject)
{
	struct onrp_mac_ie_val want = ie_val(ONRP_MAC_IE_RACH);
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RACH);
	const uint8_t res[] = {0xE0, 0x02, 0x82, 0x91, 0x39}; /* reserved bits 0-2 */
	uint8_t buf[16];

	RX_ERR(ONRP_MAC_IE_RACH, -EBADMSG, 0x18, 0, 0, 0, 0, 1, 1); /* Repeat 11 */
	RX_ERR(ONRP_MAC_IE_RACH, -EBADMSG, 0x08, 0, 0, 0, 0, 0, 1); /* Repetition 0 */
	want.rach = (struct onrp_mac_rach){
		.res = {2, true, 2}, .max_len_slots = true, .max_rach_length = 2,
		.cw_min_sig = 1, .response_window = 7, .cw_max_sig = 1,
	};
	check_rx(ONRP_MAC_IE_RACH, res, sizeof(res), &want);

	x.rach.repeat = 3;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.rach.repeat = 0;
	x.rach.cw_min_sig = 8;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.rach.cw_min_sig = 0;
	x.rach.max_rach_length = 16;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST_SUITE(mac_ie_resource, NULL, NULL, NULL, NULL, NULL);
