// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the reader of an EDHOC credential
 * (onrp_edhoc_ccs_parse(), src/edhoc/edhoc_cred.c): the CCS a node that
 * wants to join sends in message_3, and the join server's in message_2.
 *
 * What must hold: the kid of a credential that is taken lies inside the
 * input; a credential built from what was read (onrp_edhoc_ccs_build())
 * reads back to the same key and kid.
 */

#include <stdlib.h>
#include <string.h>

#include <onrp/join/edhoc.h>

#include "fuzz_common.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	uint8_t x[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN], x2[ONRP_JOIN_P256_LEN],
		y2[ONRP_JOIN_P256_LEN], fp[ONRP_EDHOC_FINGERPRINT_LEN];
	const uint8_t *kid = NULL, *kid2 = NULL;
	size_t kid_len = 0, kid2_len = 0;
	uint8_t *in = fuzz_block(data, size), *again;
	int n;

	if (onrp_edhoc_ccs_parse(in, size, x, y, &kid, &kid_len) == 0) {
		FUZZ_CHECK(kid_len == 0U || fuzz_inside(kid, kid_len, in, size));
		FUZZ_CHECK(onrp_edhoc_fingerprint(x, y, fp) == 0);
		again = malloc(size + 96U);
		n = onrp_edhoc_ccs_build("", kid, kid_len, x, y, again, size + 96U);
		FUZZ_CHECK(n > 0);
		FUZZ_CHECK(onrp_edhoc_ccs_parse(again, (size_t)n, x2, y2, &kid2, &kid2_len) == 0);
		FUZZ_CHECK(memcmp(x, x2, sizeof(x)) == 0 && memcmp(y, y2, sizeof(y)) == 0);
		FUZZ_CHECK(kid_len == kid2_len && (kid_len == 0U || memcmp(kid, kid2, kid_len) == 0));
		free(again);
	}
	free(in);
	return 0;
}

static void seeds(void)
{
	static const uint8_t kid[8] = {0x12, 0x85, 0x67, 0x37, 0x87, 0x26, 0xf2, 0xb2};
	uint8_t x[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN], ccs[ONRP_EDHOC_CRED_MAX];
	int n;

	memset(x, 0x58, sizeof(x));
	memset(y, 0x59, sizeof(y));
	n = onrp_edhoc_ccs_build("128567378726f2b2", kid, sizeof(kid), x, y, ccs, sizeof(ccs));
	fuzz_seed("node", ccs, (size_t)n);
	n = onrp_edhoc_ccs_build("jrc", kid, 1, x, y, ccs, sizeof(ccs));
	fuzz_seed("join-server", ccs, (size_t)n);
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	fuzz_seeds(seeds);
	return 0;
}
