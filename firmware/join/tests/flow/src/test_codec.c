// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The Join Request / Join Response codec (doc/cloud/cojp.org), the
 * EDHOC + OSCORE request (RFC 9668), and what the CBOR and CoAP readers
 * under them refuse. */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/cbor.h>
#include <onrp/join/cojp.h>

ZTEST(join_codec, test_ok_response)
{
	struct onrp_cojp_resp a = {.status = ONRP_COJP_OK, .network_id = 0x12345678U,
				   .long_rd_id = 0x0101U, .issued_at = 1764547200U,
				   .report_interval_s = 300U}, b;
	uint8_t buf[ONRP_COJP_RESP_MAX];
	int n;

	memset(a.mac_integrity_key, 0x11, 16);
	memset(a.mac_cipher_key, 0x22, 16);
	n = onrp_cojp_resp_encode(&a, buf, sizeof(buf));
	TC_PRINT("ok Join Response: %d octets\n", n);
	zassert_equal(n, 63, "with these values");
	zassert_equal(buf[0], 0xA7, "a map of 7");
	zassert_ok(onrp_cojp_resp_decode(buf, (size_t)n, &b));
	zassert_mem_equal(&a, &b, sizeof(a));
}

ZTEST(join_codec, test_other_responses)
{
	struct onrp_cojp_resp a = {.status = ONRP_COJP_PENDING, .retry_after_s = 30}, b;
	uint8_t buf[ONRP_COJP_RESP_MAX];
	int n = onrp_cojp_resp_encode(&a, buf, sizeof(buf));

	zassert_ok(onrp_cojp_resp_decode(buf, (size_t)n, &b));
	zassert_equal(b.status, ONRP_COJP_PENDING);
	zassert_equal(b.retry_after_s, 30);

	a = (struct onrp_cojp_resp){.status = ONRP_COJP_BLOCKED};
	strcpy(a.reason, "another key");
	n = onrp_cojp_resp_encode(&a, buf, sizeof(buf));
	zassert_ok(onrp_cojp_resp_decode(buf, (size_t)n, &b));
	zassert_equal(b.status, ONRP_COJP_BLOCKED);
	zassert_str_equal(b.reason, "another key");
}

ZTEST(join_codec, test_decode_rules)
{
	struct onrp_cojp_resp r;
	/* {1: "ok", 4: 1} — an ok without the keys */
	static const uint8_t no_keys[] = {0xA2, 0x01, 0x62, 'o', 'k', 0x04, 0x01};
	/* {1: "tenant_mismatch", 99: h'00'} — a status not known here, a key not known */
	static const uint8_t other[] = {0xA2, 0x01, 0x6F, 't', 'e', 'n', 'a', 'n', 't', '_', 'm',
					'i', 's', 'm', 'a', 't', 'c', 'h', 0x18, 0x63, 0x41, 0x00};

	zassert_equal(onrp_cojp_resp_decode(no_keys, sizeof(no_keys), &r), -EBADMSG);
	zassert_ok(onrp_cojp_resp_decode(other, sizeof(other), &r));
	zassert_equal(r.status, ONRP_COJP_BLOCKED, "not admitted");
	zassert_equal(onrp_cojp_resp_decode((const uint8_t *)"\x80", 1, &r), -EBADMSG);
}

ZTEST(join_codec, test_request)
{
	struct onrp_cojp_req a = {.hw_model = 64}, b;
	uint8_t buf[ONRP_COJP_REQ_MAX];
	/* {"x": 1, 15: 65}: a text key skipped */
	static const uint8_t text_key[] = {0xA2, 0x61, 'x', 0x01, 0x0F, 0x18, 0x41};
	int n = onrp_cojp_req_encode(&a, buf, sizeof(buf));

	zassert_equal(n, 4, "{15: 64}");
	zassert_ok(onrp_cojp_req_decode(buf, (size_t)n, &b));
	zassert_equal(b.hw_model, 64);
	zassert_ok(onrp_cojp_req_decode((const uint8_t *)"\xA0", 1, &b));
	zassert_equal(b.hw_model, 0);
	zassert_ok(onrp_cojp_req_decode(text_key, sizeof(text_key), &b));
	zassert_equal(b.hw_model, 65);
}

ZTEST(join_codec, test_comb)
{
	/* NON POST, token 2, OSCORE option {0x09, 0x00, 0x20} (PIV 0, kid 0x20), payload */
	static const uint8_t osc[] = {0x52, 0x02, 0x00, 0x01, 0xAA, 0xBB, 0x93, 0x09,
				      0x00, 0x20, 0xFF, 0x01, 0x02, 0x03};
	static const uint8_t m3[] = {0x43, 0x10, 0x11, 0x12};
	uint8_t c[64], back[64];
	const uint8_t *m3_rx;
	size_t m3_len, back_len;
	struct onrp_coap m;
	int n = onrp_cojp_comb_build(osc, sizeof(osc), m3, sizeof(m3), c, sizeof(c));

	zassert_true(n > 0);
	zassert_ok(onrp_coap_decode(&m, c, (size_t)n));
	zassert_not_null(onrp_coap_find(&m, ONRP_COAP_OPT_EDHOC));
	zassert_equal(m.payload_len, sizeof(m3) + 3);
	zassert_ok(onrp_cojp_comb_split(c, (size_t)n, &m3_rx, &m3_len, back, sizeof(back),
					&back_len));
	zassert_equal(m3_len, sizeof(m3));
	zassert_mem_equal(m3_rx, m3, sizeof(m3));
	zassert_equal(back_len, sizeof(osc));
	zassert_mem_equal(back, osc, sizeof(osc));
	zassert_equal(onrp_cojp_comb_split(osc, sizeof(osc), &m3_rx, &m3_len, back, sizeof(back),
					   &back_len),
		      -ENOENT, "a plain OSCORE request");
}

/* A map or an array that names more elements than the input has octets
 * is refused, and like every refusal leaves the reader where it was
 * (cbor.h) and gives nothing out. */
ZTEST(join_codec, test_cbor_refused_count)
{
	static const uint8_t map[] = {0xA6, 0x01}, array[] = {0x85, 0x01}, fits[] = {0xA1, 0x01, 0x02};
	struct onrp_cbor_r r;
	size_t n = 99;

	onrp_cbor_r_init(&r, map, sizeof(map));
	zassert_equal(onrp_cbor_get_map(&r, &n), -EBADMSG, "a map of 6 in 2 octets");
	zassert_equal(r.pos, 0, "its head is not taken");
	zassert_equal(onrp_cbor_peek(&r), ONRP_CBOR_MAP);
	onrp_cbor_r_init(&r, array, sizeof(array));
	zassert_equal(onrp_cbor_get_array(&r, &n), -EBADMSG, "an array of 5 in 2 octets");
	zassert_equal(r.pos, 0);
	zassert_equal(n, 99, "nothing given out");
	onrp_cbor_r_init(&r, fits, sizeof(fits));
	zassert_ok(onrp_cbor_get_map(&r, &n));
	zassert_equal(n, 1);
	zassert_equal(r.pos, 1);
}

#ifdef CONFIG_ARCH_POSIX /* 64 KiB of message: on the PC only */
/* A CoAP option can be written 269 octets longer than struct onrp_coap_opt
 * can say: the longest that fits is taken whole, a longer one refused. */
ZTEST(join_codec, test_coap_option_longer_than_its_length)
{
	/* version 1, GET, no token; Uri-Path with a length of 269 + 0xFEF2 */
	static uint8_t msg[4 + 3 + 0x10000] = {0x40, 0x01, 0x00, 0x00, 0xBE, 0xFE, 0xF2};
	struct onrp_coap m;

	zassert_ok(onrp_coap_decode(&m, msg, sizeof(msg) - 1U));
	zassert_equal(m.n_opt, 1);
	zassert_equal(m.opt[0].len, 0xFFFF);
	msg[6] = 0xF3; /* one octet more */
	zassert_equal(onrp_coap_decode(&m, msg, sizeof(msg)), -EBADMSG);
}
#endif

ZTEST_SUITE(join_codec, NULL, NULL, NULL, NULL, NULL);
