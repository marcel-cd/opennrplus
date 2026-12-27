// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the payload decoders of the MAC messages and IEs
 * (src/mac/pdu/: pdu.c and the coders it calls; TS 103 636-4 6.4.2,
 * 6.4.3 and OpenNR+'s own IEs). The input's first octet is the IE type,
 * the rest its payload. What must hold: a payload that decodes takes no
 * more octets than there are, encodes again, and what was encoded
 * decodes and encodes to the same octets.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/pdu.h>

#include "fuzz_common.h"

/* What a decoder takes although the encoder refuses to send it: the
 * decoded value is one its user checks (src/mac/core/airtime.c takes a
 * listen_every of 0 as 1 and bounds the length and the MCS). */
static bool only_received(const struct onrp_mac_ie_val *v)
{
	return v->type == ONRP_MAC_IE_ESCAPE && v->prop == ONRP_MAC_PROP_AIRTIME &&
	       (v->airtime.length == 0 || v->airtime.listen_every == 0 || v->airtime.mcs > 11);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	uint8_t out[256], again[256];
	struct onrp_mac_ie_val v, v2;
	int n, k;

	if (size < 1) {
		return 0;
	}
	n = onrp_mac_ie_payload_decode(data[0], data + 1, size - 1U, &v);
	if (n < 0) {
		FUZZ_CHECK(n == -EMSGSIZE || n == -EBADMSG || n == -ENOTSUP, "error %d", n);
		return 0;
	}
	FUZZ_CHECK((size_t)n <= size - 1U, "%d octets taken of %zu", n, size - 1U);
	FUZZ_CHECK(v.type == data[0], "type 0x%02x decoded as 0x%02x", data[0], v.type);
	k = onrp_mac_ie_payload_encode(&v, out, sizeof(out));
	if (k < 0 && only_received(&v)) {
		return 0;
	}
	FUZZ_CHECK(k >= 0, "type 0x%02x (own IE %u) decodes, encode gives %d", v.type, v.prop, k);
	FUZZ_CHECK(k <= n, "%d octets decoded, %d encoded", n, k);
	FUZZ_CHECK(onrp_mac_ie_payload_encode(&v, NULL, 0) == k, "the length asked for is another");
	FUZZ_CHECK(onrp_mac_ie_payload_decode(v.type, out, (size_t)k, &v2) == k,
		   "type 0x%02x: the encoded payload does not decode", v.type);
	FUZZ_CHECK(v2.prop == v.prop, "own IE %u decoded as %u", v.prop, v2.prop);
	FUZZ_CHECK(onrp_mac_ie_payload_encode(&v2, again, sizeof(again)) == k &&
			   memcmp(out, again, (size_t)k) == 0,
		   "type 0x%02x encoded twice: other octets", v.type);
	/* Cut short it never decodes as whole. */
	if (k > 0) {
		FUZZ_CHECK(onrp_mac_ie_payload_decode(v.type, out, (size_t)k - 1U, &v2) < k,
			   "type 0x%02x decodes without its last octet", v.type);
	}
	return 0;
}

/* ---- The first inputs: one of every message and IE ------------------------------- */

static void seed(const char *name, const struct onrp_mac_ie_val *v)
{
	uint8_t out[256];
	int n = onrp_mac_ie_payload_encode(v, out + 1, sizeof(out) - 1U);

	FUZZ_CHECK(n >= 0, "seed %s does not encode (%d)", name, n);
	out[0] = v->type;
	fuzz_seed(name, out, (size_t)n + 1U);
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	static const struct {
		const char *name;
		struct onrp_mac_ie_val v;
	} s[] = {
		{"network-beacon", {.type = ONRP_MAC_IE_NETWORK_BEACON,
			.nb = {.tx_power = true, .current = true, .nb_period = 2, .cb_period = 5,
			       .next_cluster_channel = 1665, .time_to_next_us = 40000,
			       .clusters_max_tx_power = 9, .current_cluster_channel = 1665,
			       .n_nb_channels = 2, .nb_channels = {1657, 1677}}}},
		{"cluster-beacon", {.type = ONRP_MAC_IE_CLUSTER_BEACON,
			.cb = {.sfn = 7, .tx_power = true, .fo = true, .next_channel = true,
			       .time_to_next = true, .nb_period = 2, .cb_period = 5, .count_to_trigger = 3,
			       .rel_quality = 1, .min_quality = 1, .clusters_max_tx_power = 9,
			       .frame_offset = 4, .next_cluster_channel = 1671, .time_to_next_us = 500000}}},
		{"assoc-request", {.type = ONRP_MAC_IE_ASSOC_REQ,
			.assoc_req = {.setup_cause = ONRP_MAC_SETUP_MODE_CHANGE, .n_flows = 2,
				      .power_const = true, .ft_mode = true, .current = true,
				      .harq_tx = {1, 4}, .harq_rx = {1, 4}, .flow_ids = {3, 4},
				      .nb_period = 2, .cb_period = 5, .next_cluster_channel = 1663,
				      .time_to_next_us = 123456, .current_cluster_channel = 1663}}},
		{"assoc-response", {.type = ONRP_MAC_IE_ASSOC_RESP,
			.assoc_resp = {.accepted = true, .harq_mod = true, .harq_rx = {1, 4},
				       .harq_tx = {1, 4}, .n_flows = 1, .flow_ids = {3}, .group = true,
				       .group_id = 5, .resource_tag = 6}}},
		{"assoc-release", {.type = ONRP_MAC_IE_ASSOC_RELEASE,
			.assoc_rel = {.cause = ONRP_MAC_RELEASE_OTHER}}},
		{"reconfig-request", {.type = ONRP_MAC_IE_RECONFIG_REQ,
			.reconfig = {.tx_harq = true, .rx_harq = true, .rd_capability = true, .n_flows = 2,
				     .radio_resource = ONRP_MAC_RR_RES_ALLOC_IE, .harq_tx = {1, 4},
				     .harq_rx = {1, 4}, .flows = {{false, 3}, {true, 4}}}}},
		{"sec-info", {.type = ONRP_MAC_IE_SEC_INFO,
			.sec_info = {.key_index = 1, .iv_type = ONRP_MAC_IV_RESYNC_HPC, .hpc = 0x01020304}}},
		{"load-info", {.type = ONRP_MAC_IE_LOAD_INFO,
			.load_info = {.traffic = 10, .max_assoc = 300, .ft_share = 20, .has_pt = true,
				      .has_rach = true, .has_channel = true, .pt_share = 30, .rach = 40,
				      .free = 50, .busy = 60}}},
		{"resource-allocation", {.type = ONRP_MAC_IE_RES_ALLOC,
			.res_alloc = {.alloc_type = ONRP_MAC_ALLOC_DL_UL, .add = true, .id = true,
				      .repeat = ONRP_MAC_REPEAT_FRAMES, .sfn = true, .channel = true,
				      .rlf = true, .res = {{4, false, 4}, {8, true, 2}}, .short_id = 0x1234,
				      .repetition = 100, .validity = 0xFF, .sfn_value = 9,
				      .channel_no = 1665, .sched_res_failure = 5}}},
		{"random-access", {.type = ONRP_MAC_IE_RACH,
			.rach = {.repeat = ONRP_MAC_REPEAT_FRAMES, .sfn = true, .channel = true,
				 .chan2 = true, .res = {10, false, 8}, .max_rach_length = 4,
				 .cw_min_sig = 1, .dect_delay = true, .response_window = 15,
				 .cw_max_sig = 1, .repetition = 10, .validity = 0xFF, .sfn_value = 3,
				 .channel_no = 1665, .channel2_no = 1667}}},
		{"rd-capability", {.type = ONRP_MAC_IE_RD_CAP,
			.rd_cap = {.release = 2, .op_modes = ONRP_MAC_OP_FT_PT, .mesh = true,
				   .scheduled = true, .mac_security = 1, .dlc_service = 2,
				   .phy = {.power_class = 2, .max_mcs = 4, .soft_buffer = 3, .harq_procs = 1,
					   .harq_fb_delay = 2},
				   .half_dup = true, .n_ext = 1,
				   .ext = {{.mu = 1, .beta = 1, .cap = {.max_mcs = 4, .harq_fb_delay = 2}}}}}},
		{"time-correction", {.type = ONRP_MAC_IE_ESCAPE, .time_corr = {.ticks = -70000}}},
		{"time-correction-tagged", {.type = ONRP_MAC_IE_ESCAPE,
			.time_corr = {.ticks = -300, .has_ref = true, .ref_sn = 0x234, .ref_rv = 2,
				      .joining = ONRP_MAC_JOINING_OPEN}}},
		{"airtime", {.type = ONRP_MAC_IE_ESCAPE, .prop = ONRP_MAC_PROP_AIRTIME,
			.airtime = {.length = 4, .listen_every = 4, .always_listen = true, .mcs = 3}}},
		{"route", {.type = ONRP_MAC_IE_ESCAPE, .prop = ONRP_MAC_PROP_ROUTE,
			.route = {.route = true, .need = true, .n_ch = 2, .ch = {1657, 1661}}}},
		{"ask", {.type = ONRP_MAC_IE_ESCAPE, .prop = ONRP_MAC_PROP_ASK,
			.ask = {.asker = 0x205, .rssi_dbm = -70, .plain = true}}},
	};

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	for (size_t i = 0; i < sizeof(s) / sizeof(s[0]); i++) {
		seed(s[i].name, &s[i].v);
	}
	fuzz_seeds_done();
}
