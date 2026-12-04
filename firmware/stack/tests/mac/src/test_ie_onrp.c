// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The OpenNR+ IEs of the mesh (plan 4.5, rule E1; <onrp/mac/ie.h>): the
 * route IE a parent appoints with, the "route for me" IE a node without
 * a parent asks with. Both ONRP_MAC_IE_ESCAPE with their sub-type octet.
 */

#include <errno.h>

#include <zephyr/ztest.h>

#include "util.h"

ZTEST(mac_ie_onrp, test_route)
{
	/* Sub-type 0x04, Route (1) | Need (1) | res (3) | n (3), n × res (3) |
	 * channel (13). */
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ESCAPE);
	struct onrp_mac_ie_val got;
	uint8_t buf[16];

	x.prop = ONRP_MAC_PROP_ROUTE;
	x.route = (struct onrp_mac_route_ie){.route = true, .n_ch = 2, .ch = {1657, 1663}};
	check_ie(&x, (const uint8_t[]){0x04, 0x82, 0x06, 0x79, 0x06, 0x7F}, 6);
	x.route = (struct onrp_mac_route_ie){.route = true, .need = true};
	check_ie(&x, (const uint8_t[]){0x04, 0xC0}, 2);
	x.route = (struct onrp_mac_route_ie){.route = false};
	check_ie(&x, (const uint8_t[]){0x04, 0x00}, 2);
	x.route.n_ch = ONRP_MAC_ROUTE_CH_MAX + 1;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	/* Reserved bits ignored. */
	static const uint8_t res[] = {0x04, 0xB9, 0xE6, 0x79};

	zassert_equal(onrp_mac_ie_payload_decode(ONRP_MAC_IE_ESCAPE, res, 4, &got), 4);
	zassert_equal(got.prop, ONRP_MAC_PROP_ROUTE);
	zassert_true(got.route.route && !got.route.need && got.route.n_ch == 1 &&
		     got.route.ch[0] == 1657);
}

ZTEST(mac_ie_onrp, test_ask)
{
	/* Sub-type 0x05, Plain (1) | res (7), asker (32), RSSI (int8 dBm). */
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_ESCAPE);
	struct onrp_mac_ie_val got;

	x.prop = ONRP_MAC_PROP_ASK;
	x.ask = (struct onrp_mac_ask_ie){.asker = 0x01020304, .rssi_dbm = -90, .plain = true};
	check_ie(&x, (const uint8_t[]){0x05, 0x80, 0x01, 0x02, 0x03, 0x04, 0xA6}, 7);
	x.ask = (struct onrp_mac_ask_ie){.asker = 0x0000020c};
	check_ie(&x, (const uint8_t[]){0x05, 0x00, 0x00, 0x00, 0x02, 0x0C, 0x00}, 7);
	/* Reserved bits ignored. */
	zassert_equal(onrp_mac_ie_payload_decode(ONRP_MAC_IE_ESCAPE,
						 (const uint8_t[]){0x05, 0x7F, 0, 0, 1, 0, 0xF6}, 7,
						 &got),
		      7);
	zassert_equal(got.prop, ONRP_MAC_PROP_ASK);
	zassert_true(!got.ask.plain && got.ask.asker == 0x100 && got.ask.rssi_dbm == -10);
}

ZTEST_SUITE(mac_ie_onrp, NULL, NULL, NULL, NULL, NULL);
