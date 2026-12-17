// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Pseudo EUI-64 of a Long RD ID (onrp/id.h, doc/gateway/host-link.org):
 * 02:4f:4e:52 + the Long RD ID big-endian, and back.
 */

#include <zephyr/ztest.h>

#include <onrp/id.h>

ZTEST(id, test_pseudo_eui)
{
	const uint8_t want[8] = {0x02, 0x4F, 0x4E, 0x52, 0x12, 0x34, 0x56, 0x78};
	uint8_t eui[8];
	uint32_t id = 0;

	onrp_id_pseudo_eui(0x12345678, eui);
	zassert_mem_equal(eui, want, sizeof(want));
	/* Locally administered (U/L 1), unicast (I/G 0). */
	zassert_equal(eui[0] & 0x03, 0x02);
	zassert_true(onrp_id_pseudo_long_id(eui, &id));
	zassert_equal(id, 0x12345678);
}

ZTEST(id, test_not_pseudo)
{
	/* An EUI-64 from an IEEE block (U/L 0), another local prefix. */
	const uint8_t ieee[8] = {0xF4, 0xCE, 0x36, 0x00, 0x12, 0x34, 0x56, 0x78};
	const uint8_t other[8] = {0x02, 0x4F, 0x4E, 0x53, 0x12, 0x34, 0x56, 0x78};
	uint8_t eui[8];
	uint32_t id = 7;

	zassert_false(onrp_id_pseudo_long_id(ieee, &id));
	zassert_false(onrp_id_pseudo_long_id(other, &id));
	/* 0, backend and broadcast are no node's Long RD ID. */
	onrp_id_pseudo_eui(0x00000000, eui);
	zassert_false(onrp_id_pseudo_long_id(eui, &id));
	onrp_id_pseudo_eui(0xFFFFFFFE, eui);
	zassert_false(onrp_id_pseudo_long_id(eui, &id));
	onrp_id_pseudo_eui(0xFFFFFFFF, eui);
	zassert_false(onrp_id_pseudo_long_id(eui, &id));
	zassert_equal(id, 7, "untouched");
	onrp_id_pseudo_eui(0x00000001, eui);
	zassert_true(onrp_id_pseudo_long_id(eui, &id));
	zassert_equal(id, 1);
}

ZTEST_SUITE(id, NULL, NULL, NULL, NULL, NULL);
