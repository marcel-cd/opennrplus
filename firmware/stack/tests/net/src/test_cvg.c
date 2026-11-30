// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG PDUs, TS 103 636-5 V2.2.1 cl. 6.3.2 - 6.3.6 (Figures 6.3.2-1 to
 * 6.3.2-5, 6.3.3-1, 6.3.4-1, 6.3.5-1, 6.3.6-1; Tables 6.3.2-1 to -3),
 * octets built by hand.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/cvg.h>

static void decodes(const uint8_t *b, size_t n, uint16_t ep, uint8_t type, const char *data)
{
	struct onrp_cvg_sdu s;

	zassert_ok(onrp_cvg_decode(b, n, &s));
	zassert_true(s.has_ep);
	zassert_equal(s.ep, ep, "ep 0x%04x", s.ep);
	zassert_equal(s.ie_type, type);
	zassert_equal(s.len, strlen(data));
	zassert_mem_equal(s.data, data, s.len);
}

#define DECODES(ep, type, data, ...)                                              \
	do {                                                                      \
		const uint8_t _b[] = {__VA_ARGS__};                               \
		decodes(_b, sizeof(_b), (ep), (type), (data));                    \
	} while (0)

#define FAILS(err, ...)                                                            \
	do {                                                                       \
		const uint8_t _b[] = {__VA_ARGS__};                                \
		struct onrp_cvg_sdu _s;                                            \
		zassert_equal(onrp_cvg_decode(_b, sizeof(_b), &_s), (err));        \
	} while (0)

ZTEST(cvg, test_encode_ep_transparent)
{
	/* EP Mux IE: CVG Ext 00, MT 0, type 00000, Endpoint mux 0x1C6E;
	 * Data Transparent IE: Ext 00, MT 0, type 00011, then the payload. */
	const uint8_t v[] = {0x00, 0x1C, 0x6E, 0x03, 'h', 'e', 'l', 'l', 'o'};
	uint8_t buf[16];

	zassert_equal(onrp_cvg_ep_encode(ONRP_CVG_EP_APP, (const uint8_t *)"hello", 5, NULL, 0), 9);
	zassert_equal(onrp_cvg_ep_encode(ONRP_CVG_EP_APP, (const uint8_t *)"hello", 5, buf,
					 sizeof(buf)), 9);
	zassert_mem_equal(buf, v, sizeof(v));
	zassert_equal(onrp_cvg_ep_encode(ONRP_CVG_EP_APP, (const uint8_t *)"hello", 5, buf, 8),
		      -ENOBUFS);
	zassert_equal(onrp_cvg_ep_encode(ONRP_CVG_EP_APP, NULL, 0, buf, sizeof(buf)), 4);
	zassert_equal(ONRP_CVG_EP_OVERHEAD, 4);
	decodes(v, sizeof(v), ONRP_CVG_EP_APP, ONRP_CVG_IE_DATA_TRANSPARENT, "hello");
}

ZTEST(cvg, test_encode_data_ep)
{
	/* Data EP IE: Ext 00, MT 0, type 00010; Endpoint mux 0x1C6E; SI 00,
	 * SLI 0, Resv 0, SN 0xABC; payload. */
	const uint8_t v[] = {0x02, 0x1C, 0x6E, 0x0A, 0xBC, 'h', 'i'};
	struct onrp_cvg_sdu s;
	uint8_t buf[16];

	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_APP, 0xABC, (const uint8_t *)"hi", 2,
					      buf, sizeof(buf)), 7);
	zassert_mem_equal(buf, v, sizeof(v));
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_APP, 1, (const uint8_t *)"hi", 2, NULL, 0),
		      7);
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_APP, 1, (const uint8_t *)"hi", 2, buf, 6),
		      -ENOBUFS);
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_APP, 0x1000, buf, 0, buf, sizeof(buf)),
		      -EINVAL, "13 bits");
	zassert_equal(ONRP_CVG_DATA_EP_OVERHEAD, 5);
	zassert_ok(onrp_cvg_decode(v, sizeof(v), &s));
	zassert_true(s.has_sn);
	zassert_equal(s.sn, 0xABC);
	zassert_equal(s.ep, ONRP_CVG_EP_APP);
	zassert_mem_equal(s.data, "hi", 2);
	/* The transparent IE has no sequence number. */
	zassert_ok(onrp_cvg_decode((const uint8_t *)"\x00\x1c\x6e\x03x", 5, &s));
	zassert_false(s.has_sn);
}

ZTEST(cvg, test_decode_length_fields)
{
	/* Data Transparent IE with an 8-bit (Ext 01: 0x43) and a 16-bit
	 * (Ext 10: 0x83) length; octets after it are another IE. */
	DECODES(0x1C6E, ONRP_CVG_IE_DATA_TRANSPARENT, "ab", 0x00, 0x1C, 0x6E, 0x43, 0x02, 'a', 'b',
		0x43, 0x01, 'c');
	DECODES(0x1C6E, ONRP_CVG_IE_DATA_TRANSPARENT, "ab", 0x00, 0x1C, 0x6E, 0x83, 0x00, 0x02, 'a',
		'b');
	FAILS(-EMSGSIZE, 0x00, 0x1C, 0x6E, 0x43, 0x03, 'a', 'b');
	FAILS(-EMSGSIZE, 0x00, 0x1C, 0x6E, 0x83, 0x00);
}

ZTEST(cvg, test_decode_data_ep_ie)
{
	/* Data EP IE (type 00010): EP 0x1C6F, SI 00 SLI 0 SN 7, payload. */
	DECODES(0x1C6F, ONRP_CVG_IE_DATA_EP, "xy", 0x02, 0x1C, 0x6F, 0x00, 0x07, 'x', 'y');
	/* ... with an 8-bit length over EP, SI/SN and payload (6). */
	DECODES(0x1C6F, ONRP_CVG_IE_DATA_EP, "xy", 0x42, 0x06, 0x1C, 0x6F, 0x00, 0x07, 'x', 'y');
	/* ... SLI 1: the 16-bit SDU length follows the SN. */
	DECODES(0x1C6F, ONRP_CVG_IE_DATA_EP, "xy", 0x02, 0x1C, 0x6F, 0x20, 0x07, 0x00, 0x02, 'x',
		'y');
	/* SI 01 (first segment): no reassembly. */
	FAILS(-ENOTSUP, 0x02, 0x1C, 0x6F, 0x40, 0x07, 'x', 'y');
	/* A Data IE (type 00001) under an EP Mux IE. */
	DECODES(0x1C6E, ONRP_CVG_IE_DATA, "z", 0x00, 0x1C, 0x6E, 0x01, 0x00, 0x01, 'z');
}

ZTEST(cvg, test_decode_format2)
{
	struct onrp_cvg_sdu s;
	struct onrp_cvg_iter it;
	struct onrp_cvg_ie ie;
	/* Format 2 (MT 1), F2C 00 (Data IE), Mux tag 5: 00 1 00 101. */
	const uint8_t data[] = {0x25, 0x00, 0x01, 'z'};
	/* Format 2, Ext 01, F2C 10 (type octet), Mux tag 1, length 3 over
	 * the type octet (Data Transparent) and the payload. */
	const uint8_t typed[] = {0x71, 0x03, 0x03, 'a', 'b'};

	zassert_ok(onrp_cvg_decode(data, sizeof(data), &s));
	zassert_false(s.has_ep, "Mux tag, no endpoint");
	zassert_equal(s.len, 1);
	onrp_cvg_iter_init(&it, typed, sizeof(typed));
	zassert_equal(onrp_cvg_ie_next(&it, &ie), 1);
	zassert_true(ie.mt);
	zassert_equal(ie.mux_tag, 1);
	zassert_equal(ie.type, ONRP_CVG_IE_DATA_TRANSPARENT);
	zassert_equal(ie.len, 2);
	zassert_mem_equal(ie.body, "ab", 2);
	zassert_equal(onrp_cvg_ie_next(&it, &ie), 0);
	FAILS(-EBADMSG, 0x39, 0x00); /* F2C 11: reserved */
}

ZTEST(cvg, test_decode_rejects)
{
	struct onrp_cvg_sdu s;

	/* CVG Ext 11 (6.3.2: "shall discard"). */
	FAILS(-EBADMSG, 0xC3, 'x');
	/* A Security IE (5 octets after its header) before the data. */
	FAILS(-ENOTSUP, 0x04, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x1C, 0x6E, 0x03, 'x');
	/* An ARQ Poll IE without a length cannot be skipped ... */
	FAILS(-ENOTSUP, 0x07, 0x00, 0x1C, 0x6E, 0x03, 'x');
	/* ... with one it is. */
	DECODES(0x1C6E, ONRP_CVG_IE_DATA_TRANSPARENT, "x", 0x47, 0x01, 0xAA, 0x00, 0x1C, 0x6E, 0x03,
		'x');
	/* No data IE; an EP Mux IE cut short. */
	FAILS(-ENOENT, 0x00, 0x1C, 0x6E);
	FAILS(-EMSGSIZE, 0x00, 0x1C);
	zassert_equal(onrp_cvg_decode((const uint8_t *)"", 0, &s), -ENOENT);
}

ZTEST(cvg, test_ep_names)
{
	zassert_str_equal(onrp_cvg_ep_name(ONRP_CVG_EP_APP), "application");
	zassert_str_equal(onrp_cvg_ep_name(ONRP_CVG_EP_COJP), "CoJP");
	zassert_str_equal(onrp_cvg_ep_name(0x8004), "CDD request");
	zassert_str_equal(onrp_cvg_ep_name(0x1234), "?");
	/* Annex A: the OpenNR+ values sit in the Free use range. */
	zassert_true(ONRP_CVG_EP_APP >= 0x0100 && ONRP_CVG_EP_COJP_RELAY <= 0x40FF);
}

ZTEST_SUITE(cvg, NULL, NULL, NULL, NULL, NULL);
