// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the physical header's decoder (src/phy/plcf.c,
 * TS 103 636-4 6.2.1): the input's first 5 octets as a type 1 header,
 * its first 10 as a type 2 header. What must hold: every field in its
 * range; a header with a defined format packs again, and what was packed
 * unpacks to the same header.
 */

#include <string.h>

#include <onrp/phy.h>

#include "fuzz_common.h"

/* in: of the header's exact length, so one octet read past it is a report. */
static void one(uint8_t type, const uint8_t *in, size_t n)
{
	uint8_t out[ONRP_PHY_PLCF_MAX_LEN], again[ONRP_PHY_PLCF_MAX_LEN];
	struct onrp_phy_plcf h, h2;
	bool defined;
	int len;

	FUZZ_CHECK(onrp_phy_plcf_unpack(type, in, &h) == 0, "type %u does not unpack", type);
	FUZZ_CHECK(h.type == type && h.subslots >= 1 && h.subslots <= 32 && h.tx_power <= 15 &&
			   h.mcs <= 15 && h.nss <= 3 && h.format <= 7 && h.harq.process <= 7 &&
			   h.harq.ndi <= 1 && h.harq.rv <= 3 && h.fb.format <= 15 && h.fb.info <= 0xFFF,
		   "a field out of its range");
	if (type == ONRP_PHY_PLCF_TYPE_1) {
		FUZZ_CHECK(h.mcs <= 7 && h.receiver_id == ONRP_PHY_SHORT_ID_BROADCAST, "type 1 fields");
	}
	/* Only the defined formats pack (Tables 6.2.1-1, -2, -2a). */
	defined = type == ONRP_PHY_PLCF_TYPE_1 ? h.format == 0 : h.format <= ONRP_PHY_FMT_NO_HARQ;
	len = onrp_phy_plcf_pack(&h, out);
	FUZZ_CHECK((len > 0) == defined, "format %u: pack gives %d", h.format, len);
	if (len < 0) {
		return;
	}
	FUZZ_CHECK((size_t)len == n, "packed %d octets, not %zu", len, n);
	FUZZ_CHECK(onrp_phy_plcf_unpack(type, out, &h2) == 0, "the packed header does not unpack");
	FUZZ_CHECK(h2.subslots == h.subslots && h2.transmitter_id == h.transmitter_id &&
			   h2.receiver_id == h.receiver_id && h2.mcs == h.mcs && h2.format == h.format &&
			   h2.short_network_id == h.short_network_id && h2.tx_power == h.tx_power &&
			   h2.nss == h.nss && h2.harq.process == h.harq.process &&
			   h2.harq.ndi == h.harq.ndi && h2.harq.rv == h.harq.rv &&
			   h2.fb.format == h.fb.format && h2.fb.info == h.fb.info,
		   "packed and unpacked: another header");
	FUZZ_CHECK(onrp_phy_plcf_pack(&h2, again) == len && memcmp(out, again, (size_t)len) == 0,
		   "packed twice: other octets");
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	uint8_t t1[5], t2[ONRP_PHY_PLCF_MAX_LEN];

	if (size >= sizeof(t1)) {
		memcpy(t1, data, sizeof(t1));
		one(ONRP_PHY_PLCF_TYPE_1, t1, sizeof(t1));
	}
	if (size >= sizeof(t2)) {
		memcpy(t2, data, sizeof(t2));
		one(ONRP_PHY_PLCF_TYPE_2, t2, sizeof(t2));
	}
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	const struct onrp_phy_plcf beacon = {
		.type = ONRP_PHY_PLCF_TYPE_1, .short_network_id = 0x01, .tx_power = 9,
		.transmitter_id = 0x1234, .mcs = 1, .subslots = 3,
	};
	const struct onrp_phy_plcf data = {
		.type = ONRP_PHY_PLCF_TYPE_2, .format = ONRP_PHY_FMT_HARQ, .short_network_id = 0x01,
		.tx_power = 9, .transmitter_id = 0x1234, .receiver_id = 0x5678, .mcs = 3, .subslots = 4,
		.harq = {.process = 0, .ndi = 1, .rv = 2},
		.fb = {.format = ONRP_PHY_FB_FORMAT_1, .info = 0x1A5},
	};
	struct onrp_phy_plcf answer = data;
	uint8_t out[ONRP_PHY_PLCF_MAX_LEN];

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	fuzz_seed("beacon", out, (size_t)onrp_phy_plcf_pack(&beacon, out));
	fuzz_seed("data", out, (size_t)onrp_phy_plcf_pack(&data, out));
	answer.format = ONRP_PHY_FMT_NO_HARQ;
	answer.subslots = 32;
	answer.receiver_id = ONRP_PHY_SHORT_ID_BROADCAST;
	fuzz_seed("no-feedback", out, (size_t)onrp_phy_plcf_pack(&answer, out));
	fuzz_seeds_done();
}
