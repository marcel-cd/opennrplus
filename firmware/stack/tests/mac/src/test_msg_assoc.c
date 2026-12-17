// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Association Request / Response / Release, Reconfiguration —
 * TS 103 636-4 cl. 6.4.2.4 … 6.4.2.8. */

#include "util.h"

ZTEST(mac_msg_assoc, test_req_pt)
{
	/* Setup cause 000, 1 flow, PT only; HARQ TX / RX: code 3, 10 ms
	 * (code 9) → (3 << 5) | 9; flow = UP flow 1 (000011). */
	const uint8_t v[] = {0x04, 0x00, 0x69, 0x69, 0x03};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ASSOC_REQ);

	x.assoc_req = (struct onrp_mac_assoc_req){
		.n_flows = 1, .harq_tx = {3, 9}, .harq_rx = {3, 9},
		.flow_ids = {ONRP_MAC_IE_UP_FLOW1},
	};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_msg_assoc, test_req_ft_mode)
{
	/* Cause 100, 2 flows, Power const, FT mode; Current; HARQ TX (7,
	 * 500 ms) RX (0, 0.105 ms); flows 1, 3; NB 1000 ms (3) / CB 100 ms
	 * (2); next channel 0x1FFF; Time to next; current channel 1. */
	const uint8_t v[] = {0x8B, 0x80, 0xFE, 0x00, 0x01, 0x03, 0x32, 0x1F, 0xFF,
			     0x12, 0x34, 0x56, 0x78, 0x00, 0x01};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ASSOC_REQ);

	x.assoc_req = (struct onrp_mac_assoc_req){
		.setup_cause = ONRP_MAC_SETUP_CHANNEL_CHANGE, .n_flows = 2,
		.power_const = true, .ft_mode = true, .current = true,
		.harq_tx = {7, 30}, .harq_rx = {0, 0}, .flow_ids = {1, 3},
		.nb_period = 3, .cb_period = 2, .next_cluster_channel = 0x1FFF,
		.time_to_next_us = 0x12345678, .current_cluster_channel = 1,
	};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_msg_assoc, test_req_reject)
{
	struct onrp_mac_ie_val want = ie_val(ONRP_MAC_IE_ASSOC_REQ);
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ASSOC_REQ);
	const uint8_t cur[] = {0x00, 0x80, 0x00, 0x00}; /* Current without FT mode */
	uint8_t buf[32];

	RX_ERR(ONRP_MAC_IE_ASSOC_REQ, -EBADMSG, 0xE0, 0x00, 0x00, 0x00); /* cause 111 */
	RX_ERR(ONRP_MAC_IE_ASSOC_REQ, -EBADMSG, 0x1C, 0x00, 0x00, 0x00); /* 111 flows */
	RX_ERR(ONRP_MAC_IE_ASSOC_REQ, -EBADMSG, 0x00, 0x00, 0x1F, 0x00); /* delay 31 */
	RX_ERR(ONRP_MAC_IE_ASSOC_REQ, -EBADMSG, 0x04, 0x00, 0x00, 0x00, 0x07); /* flow 7 */
	RX_ERR(ONRP_MAC_IE_ASSOC_REQ, -EBADMSG, 0x04, 0x00, 0x00, 0x00, 0x00); /* flow 0 */
	RX_ERR(ONRP_MAC_IE_ASSOC_REQ, -EBADMSG, 0x01, 0x00, 0x00, 0x00, 0x70,
	       0x00, 0x00, 0, 0, 0, 0); /* FT mode, NB period 7 */
	check_rx(ONRP_MAC_IE_ASSOC_REQ, cur, sizeof(cur), &want); /* ignored (impl.) */

	x.assoc_req.current = true; /* only with FT mode */
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.assoc_req.current = false;
	x.assoc_req.n_flows = 7;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.assoc_req.n_flows = 1; /* flow ID 0 is not a flow */
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_msg_assoc, test_resp_reject)
{
	/* ACK/NACK 0: only Reject Cause / Reject Timer (Table 6.4.2.5-2). */
	const uint8_t v1[] = {0x00, 0x03};  /* no radio capacity, 30 s */
	const uint8_t v2[] = {0x00, 0x58};  /* security error, 600 s */
	const uint8_t ign[] = {0x7F, 0x03}; /* bits 1-7 of octet 0 ignored */
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ASSOC_RESP);

	x.assoc_resp.reject_timer = 3;
	check_ie(&x, v1, sizeof(v1));
	check_rx(ONRP_MAC_IE_ASSOC_RESP, ign, sizeof(ign), &x);
	x.assoc_resp.reject_cause = ONRP_MAC_REJECT_SECURITY_ERROR;
	x.assoc_resp.reject_timer = 8;
	check_ie(&x, v2, sizeof(v2));
	RX_ERR(ONRP_MAC_IE_ASSOC_RESP, -EBADMSG, 0x00, 0x60); /* cause 6 */
	RX_ERR(ONRP_MAC_IE_ASSOC_RESP, -EBADMSG, 0x00, 0x09); /* timer 9 */
}

ZTEST(mac_msg_assoc, test_resp_accept)
{
	/* All flows accepted (111), HARQ as requested: one octet. */
	const uint8_t all[] = {0x9C};
	/* HARQ-mod, 1 flow, Group; RX (2, 2 ms) before TX (1, 0.105 ms);
	 * flow 4; Group ID 0x55; Resource Tag 0x7F. */
	const uint8_t full[] = {0xA6, 0x45, 0x20, 0x04, 0x55, 0x7F};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ASSOC_RESP);

	x.assoc_resp.accepted = true;
	x.assoc_resp.n_flows = ONRP_MAC_FLOWS_ALL;
	check_ie(&x, all, sizeof(all));
	x.assoc_resp = (struct onrp_mac_assoc_resp){
		.accepted = true, .harq_mod = true, .harq_rx = {2, 5}, .harq_tx = {1, 0},
		.n_flows = 1, .flow_ids = {4}, .group = true, .group_id = 0x55,
		.resource_tag = 0x7F,
	};
	check_ie(&x, full, sizeof(full));
}

ZTEST(mac_msg_assoc, test_release)
{
	const uint8_t v[] = {0x20}; /* long inactivity */
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ASSOC_RELEASE);
	uint8_t buf[2];

	x.assoc_rel.cause = ONRP_MAC_RELEASE_INACTIVITY;
	check_ie(&x, v, sizeof(v));
	check_rx(ONRP_MAC_IE_ASSOC_RELEASE, (const uint8_t[]){0x2F}, 1, &x);
	RX_ERR(ONRP_MAC_IE_ASSOC_RELEASE, -EBADMSG, 0xB0); /* 11 reserved */
	RX_ERR(ONRP_MAC_IE_ASSOC_RELEASE, -EBADMSG, 0xE0); /* 14 reserved */
	x.assoc_rel.cause = 15;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_msg_assoc, test_reconfig)
{
	/* TX HARQ, RX HARQ, RD Capability, 2 flows, Radio Resource 11;
	 * TX octet (1, 1 ms), RX octet (2, 2 ms); setup flow 3, release flow 2. */
	const uint8_t req[] = {0xEB, 0x24, 0x45, 0x03, 0x82};
	const uint8_t all[] = {0x1C};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_RECONFIG_REQ);
	uint8_t buf[8];

	x.reconfig = (struct onrp_mac_reconfig){
		.tx_harq = true, .rx_harq = true, .rd_capability = true, .n_flows = 2,
		.radio_resource = ONRP_MAC_RR_RES_ALLOC_IE, .harq_tx = {1, 4},
		.harq_rx = {2, 5}, .flows = {{false, 3}, {true, 2}},
	};
	check_ie(&x, req, sizeof(req));
	x.type = ONRP_MAC_IE_RECONFIG_RESP;
	check_ie(&x, req, sizeof(req));

	/* 111: "all accepted" in a response, "shall not be set" in a request. */
	x = ie_val(ONRP_MAC_IE_RECONFIG_RESP);
	x.reconfig.n_flows = ONRP_MAC_FLOWS_ALL;
	check_ie(&x, all, sizeof(all));
	RX_ERR(ONRP_MAC_IE_RECONFIG_REQ, -EBADMSG, 0x1C);
	x.type = ONRP_MAC_IE_RECONFIG_REQ;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	RX_ERR(ONRP_MAC_IE_RECONFIG_REQ, -EBADMSG, 0x80, 0x1F); /* delay 31 */
	RX_ERR(ONRP_MAC_IE_RECONFIG_REQ, -EBADMSG, 0x04, 0x3F); /* flow 63 */
}

ZTEST_SUITE(mac_msg_assoc, NULL, NULL, NULL, NULL, NULL);
