// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the MAC Header Type and the MAC common headers
 * (src/mac/pdu/hdr.c, TS 103 636-4 6.3.2, 6.3.3). What must hold: a
 * header that decodes takes no more octets than there are, encodes
 * again to as many, and those decode to the same header.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/hdr.h>

#include "fuzz_common.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	uint8_t out[16], again[16];
	struct onrp_mac_hdr h, h2;
	int n = onrp_mac_hdr_decode(data, size, &h);
	int m;

	if (n < 0) {
		FUZZ_CHECK(n == -EMSGSIZE || n == -EBADMSG || n == -ENOTSUP, "error %d", n);
		return 0;
	}
	FUZZ_CHECK(n > 0 && (size_t)n <= size, "%d octets taken of %zu", n, size);
	FUZZ_CHECK(h.sec <= ONRP_MAC_SEC_WITH_IE && h.type <= ONRP_MAC_HDR_RD_BROADCAST &&
			   h.sn <= ONRP_MAC_SN_MAX,
		   "a field out of its range");
	m = onrp_mac_hdr_encode(&h, out, sizeof(out));
	FUZZ_CHECK(m == n, "decoded %d octets, encoded %d", n, m);
	FUZZ_CHECK(onrp_mac_hdr_decode(out, (size_t)m, &h2) == m, "the encoded header does not decode");
	FUZZ_CHECK(h2.sec == h.sec && h2.type == h.type && h2.reset == h.reset && h2.dwa == h.dwa &&
			   h2.sn == h.sn && h2.nid_msb24 == h.nid_msb24 && h2.rx_addr == h.rx_addr &&
			   h2.tx_addr == h.tx_addr,
		   "encoded and decoded: another header");
	FUZZ_CHECK(onrp_mac_hdr_encode(&h2, again, sizeof(again)) == m &&
			   memcmp(out, again, (size_t)m) == 0,
		   "encoded twice: other octets");
	/* One octet less never decodes to the same length. */
	FUZZ_CHECK(onrp_mac_hdr_decode(data, (size_t)n - 1U, &h2) == -EMSGSIZE,
		   "a header cut short decodes");
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	static const struct {
		const char *name;
		struct onrp_mac_hdr h;
	} seeds[] = {
		{"data", {.sec = ONRP_MAC_SEC_NO_IE, .type = ONRP_MAC_HDR_DATA, .sn = 0x123}},
		{"beacon", {.type = ONRP_MAC_HDR_BEACON, .nid_msb24 = 0x00DECE, .tx_addr = 0x100}},
		{"unicast", {.sec = ONRP_MAC_SEC_WITH_IE, .type = ONRP_MAC_HDR_UNICAST, .reset = true,
			     .sn = 7, .rx_addr = 0x100, .tx_addr = 0x201}},
		{"broadcast", {.type = ONRP_MAC_HDR_RD_BROADCAST, .sn = 0xFFF, .tx_addr = 0x201}},
	};
	uint8_t out[16];

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	for (size_t i = 0; i < sizeof(seeds) / sizeof(seeds[0]); i++) {
		fuzz_seed(seeds[i].name, out, (size_t)onrp_mac_hdr_encode(&seeds[i].h, out, sizeof(out)));
	}
	fuzz_seeds_done();
}
