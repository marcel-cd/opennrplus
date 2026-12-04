// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The DLC Extension header chain (TS 103 636-5 5.3.3.3 - 5.3.3.6,
 * dlc_ext.c; plan 4.5d).
 */

#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>
#include <onrp/dlc.h>

/* 4.5d: the DLC Extension header chain (5.3.3.3-5.3.3.6) — a source
 * routed downlink (two Next Hop Address IEs, the routing header, the CVG
 * PDU), a Route Register, a Route Error; each back as it went. */
ZTEST(dlc_ext, test_chain)
{
	const uint8_t cvg[] = {0xAB, 0xCD, 0xEF};
	struct onrp_dlc_ext x = {
		.n_hops = 2, .hop = {0x201, 0x305},
		.route = {.dest_add = ONRP_DLC_ADDR_FROM_BACKEND, .type = ONRP_DLC_ROUTE_SOURCE,
			  .dst = 0x305},
		.kind = ONRP_DLC_EXT_CVG, .cvg = cvg, .cvg_len = sizeof(cvg),
	};
	uint8_t b[64];
	struct onrp_dlc_ext y;
	int n = onrp_dlc_ext_encode(&x, b, sizeof(b));

	/* 2 × (1 + 4), 1 + the routing header (2 + 4), 1 + 3. */
	zassert_equal(n, 10 + 7 + 4);
	zassert_equal(b[0], ONRP_DLC_EXT_NEXT_HOP);
	zassert_equal(b[10], ONRP_DLC_EXT_ROUTE);
	zassert_ok(onrp_dlc_ext_decode(b, (size_t)n, &y));
	zassert_equal(y.n_hops, 2);
	zassert_equal(y.hop[1], 0x305);
	zassert_equal(y.route.dst, 0x305);
	zassert_equal(y.route.type, ONRP_DLC_ROUTE_SOURCE);
	zassert_equal(y.kind, ONRP_DLC_EXT_CVG);
	zassert_mem_equal(y.cvg, cvg, sizeof(cvg));

	x = (struct onrp_dlc_ext){
		.route = {.dest_add = ONRP_DLC_ADDR_TO_BACKEND, .type = ONRP_DLC_ROUTE_UPLINK,
			  .src = 0x305},
		.kind = ONRP_DLC_EXT_ROUTE_REG, .sr_id = 0x201,
	};
	n = onrp_dlc_ext_encode(&x, b, sizeof(b));
	zassert_ok(onrp_dlc_ext_decode(b, (size_t)n, &y));
	zassert_equal(y.kind, ONRP_DLC_EXT_ROUTE_REG);
	zassert_equal(y.sr_id, 0x201);
	zassert_equal(y.route.src, 0x305);
	x.kind = ONRP_DLC_EXT_ROUTE_ERR;
	x.err_reason = ONRP_DLC_ERR_NEXT_LOST;
	x.err_addr = 0x407;
	n = onrp_dlc_ext_encode(&x, b, sizeof(b));
	zassert_ok(onrp_dlc_ext_decode(b, (size_t)n, &y));
	zassert_equal(y.kind, ONRP_DLC_EXT_ROUTE_ERR);
	zassert_equal(y.err_addr, 0x407);
	/* No routing header: refused. */
	b[0] = ONRP_DLC_EXT_CVG;
	zassert_equal(onrp_dlc_ext_decode(b, 3, &y), -EBADMSG);
}

ZTEST_SUITE(dlc_ext, NULL, NULL, NULL, NULL, NULL);
