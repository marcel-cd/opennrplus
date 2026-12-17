// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OSCORE against RFC 8613 Appendix C: key derivation (C.1), a protected
 * request (C.4) and its response (C.7) byte for byte, both directions;
 * then a replayed and a tampered request.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/oscore.h>

static const uint8_t SECRET[16] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
				   0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10};
static const uint8_t SALT[8] = {0x9e, 0x7c, 0xa9, 0x22, 0x23, 0x78, 0x63, 0x40};
static const uint8_t ID_SERVER = 0x01; /* the client's Sender ID is empty */

/* C.1.1 */
static const uint8_t CLIENT_SENDER_KEY[16] = {0xf0, 0x91, 0x0e, 0xd7, 0x29, 0x5e, 0x6a, 0xd4,
					      0xb5, 0x4f, 0xc7, 0x93, 0x15, 0x43, 0x02, 0xff};
static const uint8_t CLIENT_RECIPIENT_KEY[16] = {0xff, 0xb1, 0x4e, 0x09, 0x3c, 0x94, 0xc9, 0xca,
						 0xc9, 0x47, 0x16, 0x48, 0xb4, 0xf9, 0x87, 0x10};
static const uint8_t COMMON_IV[13] = {0x46, 0x22, 0xd4, 0xdd, 0x6d, 0x94, 0x41,
				      0x68, 0xee, 0xfb, 0x54, 0x98, 0x7c};
/* C.4: GET coap://localhost/tv1, token 0x00003974, MID 0x5d1f, SSN 20 */
static const uint8_t REQ_PLAIN[] = {0x44, 0x01, 0x5d, 0x1f, 0x00, 0x00, 0x39, 0x74, 0x39, 0x6c, 0x6f,
				    0x63, 0x61, 0x6c, 0x68, 0x6f, 0x73, 0x74, 0x83, 0x74, 0x76, 0x31};
static const uint8_t REQ_PROTECTED[] = {
	0x44, 0x02, 0x5d, 0x1f, 0x00, 0x00, 0x39, 0x74, 0x39, 0x6c, 0x6f, 0x63, 0x61, 0x6c,
	0x68, 0x6f, 0x73, 0x74, 0x62, 0x09, 0x14, 0xff, 0x61, 0x2f, 0x10, 0x92, 0xf1, 0x77,
	0x6f, 0x1c, 0x16, 0x68, 0xb3, 0x82, 0x5e};
/* C.7: 2.05 "Hello World!" */
static const uint8_t RSP_PLAIN[] = {0x64, 0x45, 0x5d, 0x1f, 0x00, 0x00, 0x39, 0x74, 0xff, 0x48, 0x65,
				    0x6c, 0x6c, 0x6f, 0x20, 0x57, 0x6f, 0x72, 0x6c, 0x64, 0x21};
static const uint8_t RSP_PROTECTED[] = {
	0x64, 0x44, 0x5d, 0x1f, 0x00, 0x00, 0x39, 0x74, 0x90, 0xff, 0xdb, 0xaa, 0xd1, 0xe9, 0xa7, 0xe7,
	0xb2, 0xa8, 0x13, 0xd3, 0xc3, 0x15, 0x24, 0x37, 0x83, 0x03, 0xcd, 0xaf, 0xae, 0x11, 0x91, 0x06};

static struct onrp_oscore client, server;

static void before(void *f)
{
	ARG_UNUSED(f);
	zassert_ok(onrp_join_crypto_init());
	zassert_ok(onrp_oscore_init(&client, SECRET, 16, SALT, 8, NULL, 0, &ID_SERVER, 1));
	zassert_ok(onrp_oscore_init(&server, SECRET, 16, SALT, 8, &ID_SERVER, 1, NULL, 0));
	client.ssn = 20;
}

ZTEST(oscore, test_derivation)
{
	zassert_mem_equal(client.sender_key, CLIENT_SENDER_KEY, 16);
	zassert_mem_equal(client.recipient_key, CLIENT_RECIPIENT_KEY, 16);
	zassert_mem_equal(client.common_iv, COMMON_IV, 13);
	zassert_mem_equal(server.sender_key, CLIENT_RECIPIENT_KEY, 16);
	zassert_mem_equal(server.recipient_key, CLIENT_SENDER_KEY, 16);
}

ZTEST(oscore, test_request_response)
{
	struct onrp_coap plain, got;
	struct onrp_oscore_bind cb, sb;
	uint8_t out[64], work[64];
	size_t len;

	/* Client protects C.4. */
	zassert_ok(onrp_coap_decode(&plain, REQ_PLAIN, sizeof(REQ_PLAIN)));
	zassert_ok(onrp_oscore_protect_request(&client, &plain, out, sizeof(out), &len, &cb));
	zassert_equal(len, sizeof(REQ_PROTECTED));
	zassert_mem_equal(out, REQ_PROTECTED, len);
	zassert_equal(client.ssn, 21);

	/* Server opens it: GET, Uri-Host outside, Uri-Path inside. */
	zassert_ok(onrp_oscore_open_request(&server, REQ_PROTECTED, sizeof(REQ_PROTECTED), work,
					    sizeof(work), &got, &sb));
	zassert_equal(got.code, ONRP_COAP_GET);
	zassert_equal(got.n_opt, 2);
	zassert_equal(got.opt[0].num, ONRP_COAP_OPT_URI_HOST);
	zassert_equal(got.opt[1].num, ONRP_COAP_OPT_URI_PATH);
	zassert_mem_equal(got.opt[1].val, "tv1", 3);

	/* Server protects C.7 against that request, client opens it. */
	zassert_ok(onrp_coap_decode(&plain, RSP_PLAIN, sizeof(RSP_PLAIN)));
	zassert_ok(onrp_oscore_protect_response(&server, &sb, &plain, out, sizeof(out), &len));
	zassert_equal(len, sizeof(RSP_PROTECTED));
	zassert_mem_equal(out, RSP_PROTECTED, len);
	zassert_ok(onrp_oscore_open_response(&client, &cb, RSP_PROTECTED, sizeof(RSP_PROTECTED),
					     work, sizeof(work), &got));
	zassert_equal(got.code, ONRP_COAP_CODE(2, 5));
	zassert_equal(got.payload_len, 12);
	zassert_mem_equal(got.payload, "Hello World!", 12);
}

ZTEST(oscore, test_replay_and_tamper)
{
	struct onrp_coap got;
	struct onrp_oscore_bind sb;
	uint8_t bad[sizeof(REQ_PROTECTED)], work[64];
	const uint8_t *kid;
	size_t kid_len;

	zassert_ok(onrp_oscore_request_kid(REQ_PROTECTED, sizeof(REQ_PROTECTED), &kid, &kid_len));
	zassert_equal(kid_len, 0);
	zassert_ok(onrp_oscore_open_request(&server, REQ_PROTECTED, sizeof(REQ_PROTECTED), work,
					    sizeof(work), &got, &sb));
	zassert_equal(onrp_oscore_open_request(&server, REQ_PROTECTED, sizeof(REQ_PROTECTED), work,
					       sizeof(work), &got, &sb),
		      -EPERM, "a replay must be refused");

	memcpy(bad, REQ_PROTECTED, sizeof(bad));
	bad[sizeof(bad) - 1] ^= 0x01;
	zassert_ok(onrp_oscore_init(&server, SECRET, 16, SALT, 8, &ID_SERVER, 1, NULL, 0));
	zassert_equal(onrp_oscore_open_request(&server, bad, sizeof(bad), work, sizeof(work), &got,
					       &sb),
		      -EPERM);
	/* The refused one did not move the window: the genuine one still goes. */
	zassert_ok(onrp_oscore_open_request(&server, REQ_PROTECTED, sizeof(REQ_PROTECTED), work,
					    sizeof(work), &got, &sb));
}

ZTEST_SUITE(oscore, NULL, NULL, before, NULL, NULL);
