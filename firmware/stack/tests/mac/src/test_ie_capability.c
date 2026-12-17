// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* RD Capability IE / RD capability short IE — TS 103 636-4 cl. 6.4.3.5,
 * 6.4.3.15. */

#include "util.h"

static struct onrp_mac_ie_val onrp_pt(void)
{
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RD_CAP);

	/* Release 2 (A.2.0), scheduled access, Mode 1, DLC type 0; power
	 * class IV, 1 stream; RX gain 0 dB, MCS4; 16 000 B, 4 HARQ
	 * processes; feedback delay 2 subslots. */
	x.rd_cap = (struct onrp_mac_rd_cap){
		.release = 2, .scheduled = true, .mac_security = 1,
		.phy = {.power_class = 3, .rx_gain = 5, .max_mcs = 4, .harq_procs = 2,
			.harq_fb_delay = 2},
	};
	return x;
}

ZTEST(mac_ie_capability, test_rd_cap_onrp)
{
	const uint8_t v[] = {0x02, 0x01, 0x20, 0x30, 0x54, 0x08, 0x20};
	struct onrp_mac_ie_val x = onrp_pt();

	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_ie_capability, test_rd_cap_digest_example)
{
	/* The digest's minimal PT (4.5): no security; octet 3 class IV,
	 * octet 5 code 0 / 1 process. */
	const uint8_t v[] = {0x02, 0x01, 0x00, 0x30, 0x54, 0x00, 0x20};
	struct onrp_mac_ie_val want = onrp_pt();

	want.rd_cap.mac_security = 0;
	want.rd_cap.phy.harq_procs = 0;
	check_rx(ONRP_MAC_IE_RD_CAP, v, sizeof(v), &want);
}

ZTEST(mac_ie_capability, test_rd_cap_ext)
{
	/* 1 extra PHY set, every flag; extra set μ = 2 (1), β = 16 (5). */
	const uint8_t v[] = {0x22, 0x3B, 0x30, 0x7E, 0x8B, 0x8C, 0x6C,
			     0x2A, 0x15, 0x00, 0x14, 0x00};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RD_CAP);

	x.rd_cap = (struct onrp_mac_rd_cap){
		.release = 2, .group_assignment = true, .paging = true,
		.op_modes = ONRP_MAC_OP_FT_PT, .mesh = true, .scheduled = true,
		.mac_security = 1, .dlc_service = 4,
		.phy = {7, 3, 2, 8, 11, 8, 3, 6}, .d_delay = true, .half_dup = true,
		.n_ext = 1,
		.ext = {{.mu = 1, .beta = 5, .cap = {1, 1, 1, 0, 0, 1, 1, 0}}},
	};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_ie_capability, test_rd_cap_reject)
{
	struct onrp_mac_ie_val x = onrp_pt();
	uint8_t buf[48];

	/* Table 6.4.3.5-1 reserved codes. */
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x00, 0x01, 0x20, 0x30, 0x54, 0x08, 0x20);
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x05, 0x01, 0x20, 0x30, 0x54, 0x08, 0x20);
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x02, 0x0C, 0x20, 0x30, 0x54, 0x08, 0x20);
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x02, 0x01, 0x40, 0x30, 0x54, 0x08, 0x20);
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x02, 0x01, 0x14, 0x30, 0x54, 0x08, 0x20);
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x02, 0x01, 0x20, 0x30, 0x94, 0x08, 0x20);
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x02, 0x01, 0x20, 0x30, 0x5C, 0x08, 0x20);
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x02, 0x01, 0x20, 0x30, 0x54, 0x98, 0x20);
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x02, 0x01, 0x20, 0x30, 0x54, 0x08, 0x70);
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x22, 0x01, 0x20, 0x30, 0x54, 0x08, 0x20,
	       0x80, 0x00, 0x00, 0x00, 0x00); /* μ code 4 */
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EBADMSG, 0x22, 0x01, 0x20, 0x30, 0x54, 0x08, 0x20,
	       0x0C, 0x00, 0x00, 0x00, 0x00); /* β code 6 */
	RX_ERR(ONRP_MAC_IE_RD_CAP, -EMSGSIZE, 0x22, 0x01, 0x20, 0x30, 0x54, 0x08, 0x20);

	x.rd_cap.release = 0;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.rd_cap.release = 2;
	x.rd_cap.phy.max_nss_rx = 4; /* 2-bit field (figure, digest 9.3) */
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.rd_cap.phy.max_nss_rx = 0;
	x.rd_cap.n_ext = 8;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_ie_capability, test_rd_cap_short)
{
	/* Max MCS +1, CB_MC (the OpenNR+ FT, doc/stack/mac.org), delay 2, no DWA. */
	const uint8_t v[] = {0x64};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RD_CAP_SHORT);
	uint8_t buf[2];

	x.rd_cap_short = (struct onrp_mac_rd_cap_short){
		.max_mcs = 1, .cb_mc = true, .harq_fb_delay = 2,
	};
	check_ie(&x, v, sizeof(v));
	x.rd_cap_short.dwa = true;
	check_ie(&x, (const uint8_t[]){0x65}, 1);
	RX_ERR(ONRP_MAC_IE_RD_CAP_SHORT, -EBADMSG, 0x0E); /* delay 7 */
	x.rd_cap_short.max_mcs = 4;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST_SUITE(mac_ie_capability, NULL, NULL, NULL, NULL, NULL);
