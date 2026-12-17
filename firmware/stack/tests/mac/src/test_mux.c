// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* MAC multiplexing header, padding, IE iterator — TS 103 636-4 cl. 6.3.4. */

#include "util.h"

static void check_mux(const struct onrp_mac_mux *m, const uint8_t *expect, size_t n)
{
	uint8_t buf[8];
	struct onrp_mac_mux out;

	zassert_equal(onrp_mac_mux_encode(m, buf, sizeof(buf)), (int)n);
	zassert_mem_equal(buf, expect, n);
	zassert_equal(onrp_mac_mux_decode(expect, n, &out), (int)n);
	zassert_equal(out.mac_ext, m->mac_ext);
	zassert_equal(out.type, m->type);
	zassert_equal(out.ext_type, m->ext_type);
	zassert_equal(out.len, m->len);
	for (size_t i = 0; i < n; i++) {
		zassert_equal(onrp_mac_mux_decode(expect, i, &out), -EMSGSIZE);
	}
}

ZTEST(mac_mux, test_variants)
{
	/* Fig. 6.3.4-1 options a..f, Table 6.3.4-1. */
	const uint8_t c[] = {0x09};                    /* 00: Cluster Beacon, no length */
	const uint8_t d[] = {0x51, 0x06};              /* 01: Route Info, 6 octets */
	const uint8_t e[] = {0x83, 0x01, 0x2C};        /* 10: UP flow 1, 300 octets */
	const uint8_t a[] = {0xC2};                    /* 11, len 0: Keep alive */
	const uint8_t b[] = {0xE3};                    /* 11, len 1: Association Control */
	const uint8_t f[] = {0x7F, 0x03, 0x42};        /* 01, 111111: ext 0x42, 2 octets */
	const uint8_t f16[] = {0xBF, 0x01, 0x00, 0x99}; /* 10, 111111: 255 octets */

	check_mux(&(struct onrp_mac_mux){.mac_ext = 0, .type = ONRP_MAC_IE_CLUSTER_BEACON},
		  c, 1);
	check_mux(&(struct onrp_mac_mux){.mac_ext = 1, .type = ONRP_MAC_IE_ROUTE_INFO,
					  .len = 6}, d, 2);
	check_mux(&(struct onrp_mac_mux){.mac_ext = 2, .type = ONRP_MAC_IE_UP_FLOW1,
					  .len = 300}, e, 3);
	check_mux(&(struct onrp_mac_mux){.mac_ext = 3, .type = ONRP_MAC_IE_KEEP_ALIVE},
		  a, 1);
	check_mux(&(struct onrp_mac_mux){.mac_ext = 3, .type = ONRP_MAC_IE_ASSOC_CTRL,
					  .len = 1}, b, 1);
	check_mux(&(struct onrp_mac_mux){.mac_ext = 1, .type = ONRP_MAC_IE_TYPE_EXT,
					  .ext_type = 0x42, .len = 2}, f, 3);
	check_mux(&(struct onrp_mac_mux){.mac_ext = 2, .type = ONRP_MAC_IE_TYPE_EXT,
					  .ext_type = 0x99, .len = 255}, f16, 4);
}

ZTEST(mac_mux, test_reject)
{
	uint8_t buf[8];
	struct onrp_mac_mux m;
	const uint8_t f00[] = {0x3F, 0x42};   /* option f without a length */
	const uint8_t flen0[] = {0x7F, 0x00, 0x42};

	zassert_equal(onrp_mac_mux_decode(f00, sizeof(f00), &m), -EBADMSG);
	zassert_equal(onrp_mac_mux_decode(flen0, sizeof(flen0), &m), -EBADMSG);
	/* TX: reserved type, short type with a length field, length that
	 * does not fit, length bit mismatch. */
	m = (struct onrp_mac_mux){.mac_ext = 1, .type = 0x07, .len = 1};
	zassert_equal(onrp_mac_mux_encode(&m, buf, sizeof(buf)), -EINVAL);
	m = (struct onrp_mac_mux){.mac_ext = 1, .type = ONRP_MAC_IE_KEEP_ALIVE};
	zassert_equal(onrp_mac_mux_encode(&m, buf, sizeof(buf)), -EINVAL);
	m = (struct onrp_mac_mux){.mac_ext = 1, .type = ONRP_MAC_IE_UP_FLOW1, .len = 256};
	zassert_equal(onrp_mac_mux_encode(&m, buf, sizeof(buf)), -EINVAL);
	m = (struct onrp_mac_mux){.mac_ext = 3, .type = ONRP_MAC_IE_ASSOC_CTRL, .len = 0};
	zassert_equal(onrp_mac_mux_encode(&m, buf, sizeof(buf)), -EINVAL);
	m = (struct onrp_mac_mux){.mac_ext = 0, .type = ONRP_MAC_IE_TYPE_EXT};
	zassert_equal(onrp_mac_mux_encode(&m, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_mux, test_type_valid)
{
	/* Tables 6.3.4-2..-4 reserved code points. */
	zassert_false(onrp_mac_ie_type_valid(0x07));
	zassert_false(onrp_mac_ie_type_valid(0x1E));
	zassert_false(onrp_mac_ie_type_valid(0x3D));
	zassert_false(onrp_mac_ie_type_valid(0x43));
	zassert_false(onrp_mac_ie_type_valid(0x51));
	zassert_false(onrp_mac_ie_type_valid(0x5F));
	zassert_false(onrp_mac_ie_type_valid(0x65));
	zassert_false(onrp_mac_ie_type_valid(0x7F));
	zassert_true(onrp_mac_ie_type_valid(ONRP_MAC_IE_ACCESS_TOKEN));
	zassert_true(onrp_mac_ie_type_valid(ONRP_MAC_IE_SEC_INFO_SHORT));
	zassert_true(onrp_mac_ie_type_valid(ONRP_MAC_IE_SHORT1_ESCAPE));
}

ZTEST(mac_mux, test_padding)
{
	uint8_t buf[300];
	const uint8_t p3[] = {0x40, 0x01, 0x00};

	zassert_equal(onrp_mac_padding_encode(1, buf, sizeof(buf)), 1);
	zassert_equal(buf[0], 0xC0);
	zassert_equal(onrp_mac_padding_encode(2, buf, sizeof(buf)), 2);
	zassert_equal(buf[0], 0xE0);
	zassert_equal(onrp_mac_padding_encode(3, buf, sizeof(buf)), 3);
	zassert_mem_equal(buf, p3, 3);
	zassert_equal(onrp_mac_padding_encode(257, buf, sizeof(buf)), 257);
	zassert_equal(buf[0], 0x40);
	zassert_equal(buf[1], 0xFF);
	zassert_equal(onrp_mac_padding_encode(258, buf, sizeof(buf)), 258);
	zassert_equal(buf[0], 0x80);
	zassert_equal(buf[1], 0x00);
	zassert_equal(buf[2], 0xFF);
	zassert_equal(onrp_mac_padding_encode(0, buf, sizeof(buf)), -EINVAL);
	zassert_equal(onrp_mac_padding_encode(4, buf, 3), -ENOBUFS);
}

/* Collect the IE types an iterator yields; returns the final status. */
static int walk(const uint8_t *p, size_t n, uint8_t *types, size_t *count)
{
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	int r;

	*count = 0;
	onrp_mac_ie_iter_init(&it, p, n, 0);
	while ((r = onrp_mac_ie_next(&it, &ie)) == 1) {
		types[(*count)++] = ie.type;
	}
	return r;
}

ZTEST(mac_mux, test_iter_skips)
{
	/* Reserved types (6-bit 000111, short-0 00011, short-1 00101) and
	 * every padding form are skipped by length (cl. 6.4.1, 6.4.3.8). */
	const uint8_t p[] = {
		0x47, 0x02, 0xDE, 0xAD,       /* reserved, Ext 01 */
		0xC3,                         /* reserved short, no payload */
		0xE5, 0x77,                   /* reserved short, 1 octet */
		0xC2,                         /* Keep alive */
		0xC0, 0xE0, 0x00,             /* padding 1, 2 */
		0xE3, 0x80,                   /* Association Control */
		0x40, 0x02, 0x00, 0x00,       /* padding 4 */
		0x5D, 0x04, 1, 2, 3, 4,       /* Access Token */
	};
	uint8_t t[8];
	size_t n;

	zassert_equal(walk(p, sizeof(p), t, &n), 0);
	zassert_equal(n, 3);
	zassert_equal(t[0], ONRP_MAC_IE_KEEP_ALIVE);
	zassert_equal(t[1], ONRP_MAC_IE_ASSOC_CTRL);
	zassert_equal(t[2], ONRP_MAC_IE_ACCESS_TOKEN);
}

ZTEST(mac_mux, test_iter_ext00)
{
	/* MAC_Ext 00: length from the content (impl.). Cluster Beacon
	 * without optional fields = 4 octets, Access Token = 4, then a
	 * flow SDU that runs to the end. */
	const uint8_t p[] = {
		0x09, 0x07, 0x00, 0x66, 0x00,
		0x1D, 0xCA, 0xFE, 0xF0, 0x0D,
		0x03, 0xAA, 0xBB,
	};
	const uint8_t unknown[] = {0x15, 0x00, 0x00};  /* Neighbouring, no decoder */
	const uint8_t trunc[] = {0x51, 0x06, 1, 2, 3}; /* length beyond the PDU */
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	uint8_t t[8];
	size_t n;

	onrp_mac_ie_iter_init(&it, p, sizeof(p), 0);
	zassert_equal(onrp_mac_ie_next(&it, &ie), 1);
	zassert_equal(ie.type, ONRP_MAC_IE_CLUSTER_BEACON);
	zassert_equal(ie.len, 4);
	zassert_equal(onrp_mac_ie_next(&it, &ie), 1);
	zassert_equal(ie.type, ONRP_MAC_IE_ACCESS_TOKEN);
	zassert_equal(ie.len, 4);
	zassert_equal(onrp_mac_ie_next(&it, &ie), 1);
	zassert_equal(ie.type, ONRP_MAC_IE_UP_FLOW1);
	zassert_equal(ie.len, 2);
	zassert_equal(onrp_mac_ie_next(&it, &ie), 0);

	zassert_equal(walk(unknown, sizeof(unknown), t, &n), -ENOTSUP);
	zassert_equal(walk(trunc, sizeof(trunc), t, &n), -EMSGSIZE);
	zassert_equal(n, 0);
}

ZTEST(mac_mux, test_iter_type_ext)
{
	const uint8_t p[] = {0x7F, 0x03, 0x42, 0xAA, 0xBB, 0xC1};
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;

	onrp_mac_ie_iter_init(&it, p, sizeof(p), 0);
	zassert_equal(onrp_mac_ie_next(&it, &ie), 1);
	zassert_equal(ie.type, ONRP_MAC_IE_TYPE_EXT);
	zassert_equal(ie.ext_type, 0x42);
	zassert_equal(ie.len, 2);
	zassert_equal(ie.payload[0], 0xAA);
	zassert_equal(onrp_mac_ie_next(&it, &ie), 1);
	zassert_equal(ie.type, ONRP_MAC_IE_CONFIG_REQ);
	zassert_equal(onrp_mac_ie_next(&it, &ie), 0);
}

ZTEST_SUITE(mac_mux, NULL, NULL, NULL, NULL, NULL);
