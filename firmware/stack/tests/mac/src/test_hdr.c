// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* MAC Header Type + common headers, TS 103 636-4 cl. 6.3.2, 6.3.3. */

#include "util.h"

static void check_hdr(const struct onrp_mac_hdr *h, const uint8_t *expect, size_t n)
{
	uint8_t buf[16];
	struct onrp_mac_hdr out;

	zassert_equal(onrp_mac_hdr_encode(h, buf, sizeof(buf)), (int)n);
	zassert_mem_equal(buf, expect, n);
	zassert_equal(onrp_mac_hdr_decode(expect, n, &out), (int)n);
	zassert_mem_equal(&out, h, sizeof(out));
	for (size_t i = 0; i < n; i++) {
		zassert_equal(onrp_mac_hdr_decode(expect, i, &out), -EMSGSIZE, "len %zu", i);
		zassert_equal(onrp_mac_hdr_encode(h, buf, i), -ENOBUFS, "cap %zu", i);
	}
}

ZTEST(mac_hdr, test_data)
{
	/* Version 00, security 00, type 0000; Reserved 000, Reset 1, SN 0x123. */
	const uint8_t v[] = {0x00, 0x11, 0x23};
	struct onrp_mac_hdr h = {.type = ONRP_MAC_HDR_DATA, .reset = true, .sn = 0x123};

	check_hdr(&h, v, sizeof(v));
	zassert_equal(sizeof(v), ONRP_MAC_HDR_LEN_DATA);
}

ZTEST(mac_hdr, test_beacon)
{
	/* Security 10, type 0001; Network ID MSB 24; Transmitter Address. */
	const uint8_t v[] = {0x21, 0xAB, 0xCD, 0xEF, 0x11, 0x22, 0x33, 0x44};
	struct onrp_mac_hdr h = {
		.sec = ONRP_MAC_SEC_WITH_IE, .type = ONRP_MAC_HDR_BEACON,
		.nid_msb24 = 0xABCDEF, .tx_addr = 0x11223344,
	};

	check_hdr(&h, v, sizeof(v));
	zassert_equal(sizeof(v), ONRP_MAC_HDR_LEN_BEACON);
}

ZTEST(mac_hdr, test_unicast)
{
	/* Security 01, type 0010; Reserved 00, DWA 1, Reset 0, SN 0xFFF;
	 * Receiver, Transmitter Address. */
	const uint8_t v[] = {0x12, 0x2F, 0xFF, 0x01, 0x02, 0x03, 0x04, 0x0A, 0x0B, 0x0C, 0x0D};
	struct onrp_mac_hdr h = {
		.sec = ONRP_MAC_SEC_NO_IE, .type = ONRP_MAC_HDR_UNICAST, .dwa = true,
		.sn = 0xFFF, .rx_addr = 0x01020304, .tx_addr = 0x0A0B0C0D,
	};

	check_hdr(&h, v, sizeof(v));
	zassert_equal(sizeof(v), ONRP_MAC_HDR_LEN_UNICAST);
}

ZTEST(mac_hdr, test_rd_broadcast)
{
	const uint8_t v[] = {0x03, 0x10, 0x00, 0x55, 0x66, 0x77, 0x88};
	struct onrp_mac_hdr h = {
		.type = ONRP_MAC_HDR_RD_BROADCAST, .reset = true, .tx_addr = 0x55667788,
	};

	check_hdr(&h, v, sizeof(v));
	zassert_equal(sizeof(v), ONRP_MAC_HDR_LEN_RD_BROADCAST);
}

ZTEST(mac_hdr, test_reserved_bits_ignored)
{
	/* cl. 6.4.1: reserved bits are ignored by the receiver. */
	const uint8_t data[] = {0x00, 0xF1, 0x23};
	const uint8_t uni[] = {0x02, 0xC0, 0x01, 0, 0, 0, 1, 0, 0, 0, 2};
	struct onrp_mac_hdr h;

	zassert_equal(onrp_mac_hdr_decode(data, sizeof(data), &h), 3);
	zassert_true(h.reset);
	zassert_equal(h.sn, 0x123);
	zassert_false(h.dwa);
	zassert_equal(onrp_mac_hdr_decode(uni, sizeof(uni), &h), 11);
	zassert_equal(h.sn, 1);
	zassert_false(h.dwa);
	zassert_false(h.reset);
}

ZTEST(mac_hdr, test_rx_reject)
{
	struct onrp_mac_hdr h;
	const uint8_t version[] = {0x40, 0x00, 0x00};   /* Version 01 */
	const uint8_t sec11[] = {0x30, 0x00, 0x00};     /* MAC security 11 */
	const uint8_t type4[] = {0x04, 0x00, 0x00};     /* type 0100 */
	const uint8_t esc[] = {0x0F, 0x00, 0x00};       /* Escape */
	const uint8_t nid0[] = {0x01, 0, 0, 0, 0x11, 0x22, 0x33, 0x44};
	const uint8_t tx0[] = {0x01, 0x12, 0x34, 0x56, 0, 0, 0, 0};
	const uint8_t txbc[] = {0x03, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF};
	const uint8_t rx0[] = {0x02, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 1};

	zassert_equal(onrp_mac_hdr_decode(version, 3, &h), -EBADMSG);
	zassert_equal(onrp_mac_hdr_decode(sec11, 3, &h), -EBADMSG);
	zassert_equal(onrp_mac_hdr_decode(type4, 3, &h), -EBADMSG);
	zassert_equal(onrp_mac_hdr_decode(esc, 3, &h), -ENOTSUP);
	zassert_equal(onrp_mac_hdr_decode(nid0, sizeof(nid0), &h), -EBADMSG);
	zassert_equal(onrp_mac_hdr_decode(tx0, sizeof(tx0), &h), -EBADMSG);
	zassert_equal(onrp_mac_hdr_decode(txbc, sizeof(txbc), &h), -EBADMSG);
	zassert_equal(onrp_mac_hdr_decode(rx0, sizeof(rx0), &h), -EBADMSG);
	zassert_equal(onrp_mac_hdr_decode(version, 0, &h), -EMSGSIZE);
}

ZTEST(mac_hdr, test_tx_reject)
{
	uint8_t buf[16];
	struct onrp_mac_hdr h = {.type = ONRP_MAC_HDR_DATA, .sn = 0x1000};

	zassert_equal(onrp_mac_hdr_encode(&h, buf, sizeof(buf)), -EINVAL);
	h = (struct onrp_mac_hdr){.sec = 3, .type = ONRP_MAC_HDR_DATA};
	zassert_equal(onrp_mac_hdr_encode(&h, buf, sizeof(buf)), -EINVAL);
	h = (struct onrp_mac_hdr){.type = ONRP_MAC_HDR_ESCAPE};
	zassert_equal(onrp_mac_hdr_encode(&h, buf, sizeof(buf)), -EINVAL);
	h = (struct onrp_mac_hdr){.type = ONRP_MAC_HDR_BEACON, .tx_addr = 1};
	zassert_equal(onrp_mac_hdr_encode(&h, buf, sizeof(buf)), -EINVAL); /* NID 0 */
	h.nid_msb24 = 0x1000000;
	zassert_equal(onrp_mac_hdr_encode(&h, buf, sizeof(buf)), -EINVAL); /* > 24 bit */
	h.nid_msb24 = 1;
	h.tx_addr = ONRP_MAC_LONG_ID_BROADCAST;
	zassert_equal(onrp_mac_hdr_encode(&h, buf, sizeof(buf)), -EINVAL);
	h = (struct onrp_mac_hdr){.type = ONRP_MAC_HDR_UNICAST, .tx_addr = 1};
	zassert_equal(onrp_mac_hdr_encode(&h, buf, sizeof(buf)), -EINVAL); /* RX 0 */
}

ZTEST_SUITE(mac_hdr, NULL, NULL, NULL, NULL, NULL);
