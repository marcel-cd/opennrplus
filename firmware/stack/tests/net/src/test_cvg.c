// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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

	zassert_equal(onrp_cvg_ep_encode(ONRP_CVG_EP_ENVELOPE, (const uint8_t *)"hello", 5, NULL, 0), 9);
	zassert_equal(onrp_cvg_ep_encode(ONRP_CVG_EP_ENVELOPE, (const uint8_t *)"hello", 5, buf,
					 sizeof(buf)), 9);
	zassert_mem_equal(buf, v, sizeof(v));
	zassert_equal(onrp_cvg_ep_encode(ONRP_CVG_EP_ENVELOPE, (const uint8_t *)"hello", 5, buf, 8),
		      -ENOBUFS);
	zassert_equal(onrp_cvg_ep_encode(ONRP_CVG_EP_ENVELOPE, NULL, 0, buf, sizeof(buf)), 4);
	zassert_equal(ONRP_CVG_EP_OVERHEAD, 4);
	decodes(v, sizeof(v), ONRP_CVG_EP_ENVELOPE, ONRP_CVG_IE_DATA_TRANSPARENT, "hello");
}

ZTEST(cvg, test_encode_data_ep)
{
	/* Data EP IE: Ext 01 (8-bit length), MT 0, type 00010; length 6
	 * (the octets after it); Endpoint mux 0x1C6E; SI 00, SLI 0, Resv 0,
	 * SN 0xABC; payload. */
	const uint8_t v[] = {0x42, 0x06, 0x1C, 0x6E, 0x0A, 0xBC, 'h', 'i'};
	struct onrp_cvg_sdu s;
	uint8_t buf[16];

	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_ENVELOPE, ONRP_CVG_SI_COMPLETE, 0xABC, 0,
					      (const uint8_t *)"hi", 2, buf, sizeof(buf)), 8);
	zassert_mem_equal(buf, v, sizeof(v));
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_ENVELOPE, 0, 1, 0, (const uint8_t *)"hi", 2,
					      NULL, 0), 8);
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_ENVELOPE, 0, 1, 0, (const uint8_t *)"hi", 2,
					      buf, 7), -ENOBUFS);
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_ENVELOPE, 0, 0x1000, 0, buf, 0, buf,
					      sizeof(buf)), -EINVAL, "13 bits");
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_ENVELOPE, ONRP_CVG_SI_FIRST, 1, 5, buf, 1, buf,
					      sizeof(buf)), -EINVAL, "no offset on a first segment");
	zassert_equal(ONRP_CVG_DATA_EP_OVERHEAD, 6);
	zassert_ok(onrp_cvg_decode(v, sizeof(v), &s));
	zassert_true(s.has_sn);
	zassert_equal(s.sn, 0xABC);
	zassert_equal(s.si, ONRP_CVG_SI_COMPLETE);
	zassert_equal(s.ep, ONRP_CVG_EP_ENVELOPE);
	zassert_equal(s.len, 2);
	zassert_mem_equal(s.data, "hi", 2);
	/* The transparent IE has no sequence number. */
	zassert_ok(onrp_cvg_decode((const uint8_t *)"\x00\x1c\x6e\x03x", 5, &s));
	zassert_false(s.has_sn);
}

ZTEST(cvg, test_encode_segments)
{
	/* 6.2.7 / Table 6.3.4-1: first (SI 01, no offset), middle (SI 11)
	 * and last (SI 10) with the 16-bit Segmentation offset, one SN. */
	const uint8_t first[] = {0x42, 0x06, 0x1C, 0x6E, 0x40, 0x07, 'a', 'b'};
	const uint8_t middle[] = {0x42, 0x08, 0x1C, 0x6E, 0xC0, 0x07, 0x00, 0x02, 'c', 'd'};
	const uint8_t last[] = {0x42, 0x07, 0x1C, 0x6E, 0x80, 0x07, 0x01, 0x04, 'e'};
	struct onrp_cvg_sdu s;
	uint8_t buf[16];

	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_ENVELOPE, ONRP_CVG_SI_FIRST, 7, 0,
					      (const uint8_t *)"ab", 2, buf, sizeof(buf)), 8);
	zassert_mem_equal(buf, first, sizeof(first));
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_ENVELOPE, ONRP_CVG_SI_MIDDLE, 7, 2,
					      (const uint8_t *)"cd", 2, buf, sizeof(buf)), 10);
	zassert_mem_equal(buf, middle, sizeof(middle));
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_ENVELOPE, ONRP_CVG_SI_LAST, 7, 0x104,
					      (const uint8_t *)"e", 1, buf, sizeof(buf)), 9);
	zassert_mem_equal(buf, last, sizeof(last));

	zassert_ok(onrp_cvg_decode(first, sizeof(first), &s));
	zassert_equal(s.si, ONRP_CVG_SI_FIRST);
	zassert_equal(s.offset, 0);
	zassert_equal(s.len, 2);
	zassert_ok(onrp_cvg_decode(middle, sizeof(middle), &s));
	zassert_equal(s.si, ONRP_CVG_SI_MIDDLE);
	zassert_equal(s.offset, 2);
	zassert_mem_equal(s.data, "cd", 2);
	zassert_ok(onrp_cvg_decode(last, sizeof(last), &s));
	zassert_equal(s.si, ONRP_CVG_SI_LAST);
	zassert_equal(s.offset, 0x104);
	zassert_equal(s.sn, 7);
	zassert_equal(s.len, 1);
	/* The offset cut short. */
	zassert_equal(onrp_cvg_decode(last, 6, &s), -EMSGSIZE);
}

ZTEST(cvg, test_length_field_width)
{
	static uint8_t pay[300], buf[320];
	struct onrp_cvg_sdu s;

	/* 6.3.4: the length covers the octets after it: EP + SI/SN (4) +
	 * payload. Up to 255 the 8-bit field (Ext 01), then 16 bits (Ext 10). */
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_ENVELOPE, 0, 1, 0, pay, 251, buf, sizeof(buf)),
		      2 + 4 + 251);
	zassert_equal(buf[0], 0x42);
	zassert_equal(buf[1], 255);
	zassert_equal(onrp_cvg_data_ep_encode(ONRP_CVG_EP_ENVELOPE, 0, 1, 0, pay, 252, buf, sizeof(buf)),
		      3 + 4 + 252);
	zassert_equal(buf[0], 0x82);
	zassert_equal((buf[1] << 8) | buf[2], 256);
	zassert_ok(onrp_cvg_decode(buf, 3 + 4 + 252, &s));
	zassert_equal(s.len, 252);
	/* The room for a payload in an IE of `cap` octets. */
	zassert_equal(onrp_cvg_data_ep_room(5, false), 0, "header only");
	zassert_equal(onrp_cvg_data_ep_room(6, false), 0);
	zassert_equal(onrp_cvg_data_ep_room(7, false), 1);
	zassert_equal(onrp_cvg_data_ep_room(9, true), 1, "2 more for the offset");
	zassert_equal(onrp_cvg_data_ep_room(257, false), 251, "8-bit length full");
	zassert_equal(onrp_cvg_data_ep_room(258, false), 251, "a 16-bit length gains nothing yet");
	zassert_equal(onrp_cvg_data_ep_room(259, false), 252);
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
	/* SI 01 (first segment) without a length: to the end of the PDU. */
	DECODES(0x1C6F, ONRP_CVG_IE_DATA_EP, "xy", 0x02, 0x1C, 0x6F, 0x40, 0x07, 'x', 'y');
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
	/* An IE the codec does not know, without a length, cannot be skipped ... */
	FAILS(-ENOTSUP, 0x09, 0x00, 0x1C, 0x6E, 0x03, 'x');
	/* ... an ARQ Poll IE can: 2 octets (6.3.10) ... */
	DECODES(0x1C6E, ONRP_CVG_IE_DATA_TRANSPARENT, "x", 0x07, 0x00, 0x05, 0x00, 0x1C, 0x6E, 0x03,
		'x');
	/* ... and anything with a length. */
	DECODES(0x1C6E, ONRP_CVG_IE_DATA_TRANSPARENT, "x", 0x47, 0x01, 0xAA, 0x00, 0x1C, 0x6E, 0x03,
		'x');
	/* No data IE; an EP Mux IE cut short. */
	FAILS(-ENOENT, 0x00, 0x1C, 0x6E);
	FAILS(-EMSGSIZE, 0x00, 0x1C);
	/* An EP Mux IE whose length field (Ext 01: 0x40) says less than its
	 * two octets: the octets after it are not its endpoint. */
	FAILS(-EMSGSIZE, 0x40, 0x00, 0x03, 'x');
	FAILS(-EMSGSIZE, 0x40, 0x01, 0x1C, 0x03, 'x');
	zassert_equal(onrp_cvg_decode((const uint8_t *)"", 0, &s), -ENOENT);
}

/* An EP Mux IE whose length field leaves no room for the endpoint names
 * none: the octets behind it are the next IE, or not the PDU's at all. */
ZTEST(cvg, test_decode_ep_mux_too_short)
{
	/* CVG Ext 01 with length 0, then a Data Transparent IE: its header
	 * and first octet are not an endpoint (0x0311). */
	FAILS(-EMSGSIZE, 0x40, 0x00, 0x03, 0x11, 0x22);
	/* Length 1: half an endpoint. */
	FAILS(-EMSGSIZE, 0x40, 0x01, 0x1C, 0x03, 'x');
	/* The same in header format 2 (F2C 10, the type in the next octet):
	 * the length covers the type octet only. The PDU ends there. */
	FAILS(-EMSGSIZE, 0x00, 0x1C, 0x2A, 0x73, 0x01, 0x00);
	/* With room for it the endpoint is taken. */
	DECODES(0x1C6E, ONRP_CVG_IE_DATA_TRANSPARENT, "x", 0x40, 0x02, 0x1C, 0x6E, 0x03, 'x');
}

ZTEST(cvg, test_ep_names)
{
	zassert_str_equal(onrp_cvg_ep_name(ONRP_CVG_EP_ENVELOPE), "OpenNR+ messages");
	zassert_str_equal(onrp_cvg_ep_name(ONRP_CVG_EP_APP), "application");
	zassert_str_equal(onrp_cvg_ep_name(ONRP_CVG_EP_COJP), "CoJP");
	zassert_str_equal(onrp_cvg_ep_name(0x8004), "CDD request");
	zassert_str_equal(onrp_cvg_ep_name(0x1234), "?");
	/* Annex A: the OpenNR+ values sit in the Free use range. */
	zassert_true(ONRP_CVG_EP_ENVELOPE >= 0x0100 && ONRP_CVG_EP_APP_Q1 <= 0x40FF);
}

/* Rule Q1: the number an endpoint's QoS 1 messages travel under. */
ZTEST(cvg, test_ep_q1)
{
	zassert_equal(onrp_cvg_ep_q1(ONRP_CVG_EP_ENVELOPE), ONRP_CVG_EP_ENVELOPE_Q1);
	zassert_equal(onrp_cvg_ep_of_q1(ONRP_CVG_EP_ENVELOPE_Q1), ONRP_CVG_EP_ENVELOPE);
	zassert_equal(onrp_cvg_ep_q1(ONRP_CVG_EP_APP), ONRP_CVG_EP_APP_Q1);
	zassert_equal(onrp_cvg_ep_of_q1(ONRP_CVG_EP_APP_Q1), ONRP_CVG_EP_APP);
	zassert_equal(onrp_cvg_ep_q1(0x2000), 0x2001); /* an app's: the next */
	zassert_equal(onrp_cvg_ep_of_q1(0x2001), 0x2000);
	zassert_equal(onrp_cvg_ep_q1(0x2001), 0); /* not an endpoint */
	zassert_equal(onrp_cvg_ep_of_q1(0x2000), 0);
	/* OpenNR+'s own and the registered ones: none. */
	zassert_equal(onrp_cvg_ep_q1(ONRP_CVG_EP_COJP_MGMT), 0);
	zassert_equal(onrp_cvg_ep_of_q1(ONRP_CVG_EP_COJP_RELAY), 0);
	zassert_equal(onrp_cvg_ep_q1(ONRP_CVG_EP_CDD_REQ), 0);
	zassert_equal(onrp_cvg_ep_of_q1(ONRP_CVG_EP_CDD_RESP), 0);
}

ZTEST_SUITE(cvg, NULL, NULL, NULL, NULL, NULL);
