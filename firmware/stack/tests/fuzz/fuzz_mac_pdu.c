// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the parse of a whole MAC PDU (src/mac/pdu/pdu.c,
 * mux.c, hdr.c; TS 103 636-4 6.3.1): the header, then every IE decoded.
 * What must hold: everything the parser gives lies inside the input;
 * the PDU built again from what was parsed (the builder of pdu.h) parses
 * to the same IEs, and built a second time it is the same octets.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/pdu.h>

#include "fuzz_common.h"

#define PDU_MAX 2048U           /* the longest input rebuilt */
#define OUT_MAX (3U * PDU_MAX)  /* an IE without a length gets one: 2 octets more at most */

struct shape {
	unsigned int ies;
	uint8_t type[PDU_MAX];
};

/* Parse pdu; with out != NULL build it again there. The IEs that the
 * builder takes are counted and named in sh. Returns the built length, 0
 * if the PDU does not parse. */
static size_t pass(const uint8_t *pdu, size_t len, uint8_t *out, struct shape *sh)
{
	struct onrp_mac_pdu_builder b = {0};
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie_val v;
	struct onrp_mac_ie ie;
	struct onrp_mac_hdr h;
	int n = onrp_mac_pdu_parse(pdu, len, &h, &it);
	int r;

	sh->ies = 0;
	if (n < 0) {
		FUZZ_CHECK(n == -EMSGSIZE || n == -EBADMSG || n == -ENOTSUP, "header: error %d", n);
		return 0;
	}
	FUZZ_CHECK((size_t)n <= len, "header of %d octets in %zu", n, len);
	if (out != NULL) {
		FUZZ_CHECK(onrp_mac_pdu_begin(&b, out, OUT_MAX, &h) == 0, "the parsed header does not build");
	}
	while ((r = onrp_mac_ie_next(&it, &ie)) > 0) {
		int err = onrp_mac_ie_parse(&ie, &v);

		FUZZ_CHECK(fuzz_inside(pdu, len, ie.payload, ie.len), "an IE's payload outside the PDU");
		FUZZ_CHECK(err == 0 || err == -ENOTSUP || err == -EBADMSG || err == -EMSGSIZE,
			   "IE 0x%02x: error %d", ie.type, err);
		if (out == NULL) {
			continue;
		}
		/* Decoded: as the stack sends it. Not decoded, or one only
		 * ever received: its octets as they came (a short IE without
		 * a decoder has no way into the builder). */
		if (err == 0 && onrp_mac_pdu_add(&b, &v) == 0) {
			sh->type[sh->ies++] = ie.type;
		} else if (onrp_mac_pdu_add_sdu(&b, ie.type, ie.payload, ie.len) == 0) {
			sh->type[sh->ies++] = ie.type;
		}
		FUZZ_CHECK(onrp_mac_pdu_len(&b) <= OUT_MAX, "the builder wrote past its buffer");
	}
	FUZZ_CHECK(r == 0 || r == -EMSGSIZE || r == -EBADMSG || r == -ENOTSUP, "walk: error %d", r);
	return out != NULL ? onrp_mac_pdu_len(&b) : (size_t)n;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static uint8_t one[OUT_MAX], two[OUT_MAX];
	static struct shape a, b;
	size_t n1, n2;

	if (size > PDU_MAX) {
		return -1;
	}
	n1 = pass(data, size, one, &a);
	if (n1 == 0) {
		return 0;
	}
	/* What the stack built itself parses whole, to the same IEs ... */
	n2 = pass(one, n1, two, &b);
	FUZZ_CHECK(n2 != 0, "the PDU built again does not parse");
	FUZZ_CHECK(a.ies == b.ies && memcmp(a.type, b.type, a.ies) == 0,
		   "built again: %u IEs became %u, or others", a.ies, b.ies);
	/* ... and builds to the same octets. */
	FUZZ_CHECK(n1 == n2 && memcmp(one, two, n1) == 0, "built twice: other octets");
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	const struct onrp_mac_hdr beacon = {.type = ONRP_MAC_HDR_BEACON, .nid_msb24 = 0x00DECE,
					    .tx_addr = 0x100};
	const struct onrp_mac_hdr unicast = {.type = ONRP_MAC_HDR_UNICAST, .sn = 5, .rx_addr = 0x100,
					     .tx_addr = 0x201};
	const struct onrp_mac_hdr data = {.type = ONRP_MAC_HDR_DATA, .sn = 9};
	const struct onrp_mac_ie_val cb = {.type = ONRP_MAC_IE_CLUSTER_BEACON,
					   .cb = {.sfn = 3, .nb_period = 2, .cb_period = 5}};
	const struct onrp_mac_ie_val rach = {.type = ONRP_MAC_IE_RACH,
		.rach = {.repeat = ONRP_MAC_REPEAT_FRAMES, .res = {10, false, 8}, .max_rach_length = 4,
			 .cw_min_sig = 1, .response_window = 15, .cw_max_sig = 1, .repetition = 10,
			 .validity = 0xFF}};
	const struct onrp_mac_ie_val route = {.type = ONRP_MAC_IE_ROUTE_INFO,
					      .route_info = {.sink_addr = 0x100, .route_cost = 0}};
	const struct onrp_mac_ie_val token = {.type = ONRP_MAC_IE_ACCESS_TOKEN, .access_token = {7}};
	const struct onrp_mac_ie_val req = {.type = ONRP_MAC_IE_ASSOC_REQ,
		.assoc_req = {.n_flows = 1, .harq_tx = {1, 4}, .harq_rx = {1, 4}, .flow_ids = {3}}};
	const struct onrp_mac_ie_val cap = {.type = ONRP_MAC_IE_RD_CAP,
		.rd_cap = {.release = 2, .mac_security = 1, .phy = {.max_mcs = 4, .harq_fb_delay = 2}}};
	const struct onrp_mac_ie_val ka = {.type = ONRP_MAC_IE_KEEP_ALIVE};
	static const uint8_t sdu[] = {0x20, 0x01, 0x04, 0x40, 0x00, 0x00, 0x02, 0x01, 0x01};
	struct onrp_mac_pdu_builder b;
	uint8_t out[128];

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	(void)onrp_mac_pdu_begin(&b, out, sizeof(out), &beacon);
	(void)onrp_mac_pdu_add(&b, &cb);
	(void)onrp_mac_pdu_add(&b, &rach);
	(void)onrp_mac_pdu_add(&b, &route);
	(void)onrp_mac_pdu_add(&b, &token);
	(void)onrp_mac_pdu_add_padding(&b, 5);
	fuzz_seed("cluster-beacon", out, onrp_mac_pdu_len(&b));
	(void)onrp_mac_pdu_begin(&b, out, sizeof(out), &unicast);
	(void)onrp_mac_pdu_add(&b, &req);
	(void)onrp_mac_pdu_add(&b, &cap);
	(void)onrp_mac_pdu_add(&b, &token);
	fuzz_seed("assoc-request", out, onrp_mac_pdu_len(&b));
	(void)onrp_mac_pdu_begin(&b, out, sizeof(out), &data);
	(void)onrp_mac_pdu_add(&b, &ka);
	(void)onrp_mac_pdu_add_time_corr_ref(&b, 8, 0, ONRP_MAC_JOINING_CLOSED, -12);
	(void)onrp_mac_pdu_add_sdu(&b, ONRP_MAC_IE_UP_FLOW1, sdu, sizeof(sdu));
	(void)onrp_mac_pdu_add_padding(&b, 1);
	fuzz_seed("data", out, onrp_mac_pdu_len(&b));
	fuzz_seeds_done();
}
