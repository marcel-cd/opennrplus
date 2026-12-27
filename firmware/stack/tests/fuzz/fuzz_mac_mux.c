// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the MAC multiplexing header and the walk over the IEs
 * of a PDU (src/mac/pdu/mux.c, TS 103 636-4 6.3.4). The input is what
 * follows a MAC common header. What must hold: a mux header that decodes
 * lies inside the input and, for a defined IE type, encodes again to the
 * same octets' meaning; the walk ends, every IE it gives lies inside the
 * input, and after an error it gives nothing more.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/mux.h>

#include "fuzz_common.h"

static void mux(const uint8_t *data, size_t size)
{
	struct onrp_mac_mux m, m2;
	uint8_t out[8], again[8];
	int n = onrp_mac_mux_decode(data, size, &m);
	int k;

	if (n < 0) {
		FUZZ_CHECK(n == -EMSGSIZE || n == -EBADMSG, "error %d", n);
		return;
	}
	FUZZ_CHECK(n >= 1 && n <= 4 && (size_t)n <= size, "%d octets taken of %zu", n, size);
	FUZZ_CHECK(m.mac_ext <= 3, "MAC_Ext %u", m.mac_ext);
	k = onrp_mac_mux_encode(&m, out, sizeof(out));
	/* A reserved type is skipped by its length, never sent. */
	FUZZ_CHECK((k > 0) == onrp_mac_ie_type_valid(m.type), "type 0x%02x: encode gives %d", m.type,
		   k);
	if (k < 0) {
		return;
	}
	FUZZ_CHECK(k == n, "decoded %d octets, encoded %d", n, k);
	FUZZ_CHECK(onrp_mac_mux_decode(out, (size_t)k, &m2) == k && m2.mac_ext == m.mac_ext &&
			   m2.type == m.type && m2.ext_type == m.ext_type && m2.len == m.len,
		   "encoded and decoded: another mux header");
	FUZZ_CHECK(onrp_mac_mux_encode(&m2, again, sizeof(again)) == k &&
			   memcmp(out, again, (size_t)k) == 0,
		   "encoded twice: other octets");
}

static void walk(const uint8_t *data, size_t size, size_t from)
{
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	size_t steps = 0;
	int r;

	onrp_mac_ie_iter_init(&it, data, size, from);
	while ((r = onrp_mac_ie_next(&it, &ie)) > 0) {
		FUZZ_CHECK(++steps <= size, "more IEs than octets");
		FUZZ_CHECK(fuzz_inside(data, size, ie.payload, ie.len), "an IE's payload outside the PDU");
		FUZZ_CHECK(ie.payload + ie.len <= data + it.pos && it.pos <= size, "the walk is past its IE");
		FUZZ_CHECK(onrp_mac_ie_type_valid(ie.type) && ie.type != ONRP_MAC_IE_PADDING &&
				   ie.type != ONRP_MAC_IE_SHORT0_PADDING &&
				   ie.type != ONRP_MAC_IE_SHORT1_PADDING,
			   "padding or a reserved type 0x%02x given", ie.type);
	}
	FUZZ_CHECK(r == 0 || r == -EMSGSIZE || r == -EBADMSG || r == -ENOTSUP, "error %d", r);
	FUZZ_CHECK(it.pos == size, "the walk stopped at %zu of %zu", it.pos, size);
	FUZZ_CHECK(onrp_mac_ie_next(&it, &ie) == 0, "an IE after the end");
}

/* Padding of every length the first two octets name: no IE, no error. */
static void padding(const uint8_t *data, size_t size)
{
	uint8_t buf[1024];
	size_t n = size >= 2 ? ((size_t)(data[0] << 8 | data[1]) % sizeof(buf)) + 1U : 1U;
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;

	FUZZ_CHECK(onrp_mac_padding_encode(n, buf, sizeof(buf)) == (int)n, "padding of %zu", n);
	onrp_mac_ie_iter_init(&it, buf, n, 0);
	FUZZ_CHECK(onrp_mac_ie_next(&it, &ie) == 0 && it.pos == n, "padding of %zu read as an IE", n);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	mux(data, size);
	walk(data, size, 0);
	walk(data, size, size / 2U);
	padding(data, size);
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	/* Keep alive (short, no payload), RD Status (short, one octet), Route
	 * Info with an 8-bit length, a flow's SDU with a 16-bit length, the
	 * type extension, padding to the end. */
	static const uint8_t several[] = {0xC2, 0xE1, 0x25, 0x51, 0x06, 0x00, 0x00, 0x01, 0x00,
					  0x08, 0x01, 0x83, 0x00, 0x03, 0xAA, 0xBB, 0xCC, 0x7F,
					  0x02, 0x55, 0x99, 0x40, 0x02, 0x00, 0x00};
	/* Association Release without a length (MAC_Ext 00), then a flow to the end. */
	static const uint8_t no_length[] = {0x0C, 0x20, 0x03, 0x01, 0x02, 0x03};

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	fuzz_seed("several", several, sizeof(several));
	fuzz_seed("no-length", no_length, sizeof(no_length));
	fuzz_seeds_done();
}
