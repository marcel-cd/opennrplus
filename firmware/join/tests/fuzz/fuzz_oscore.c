// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the OSCORE readers (src/oscore/): the option, a
 * request at a server, a response at a client. A client and a server with
 * one fixed context each; the first octet says where the rest goes:
 *
 *   0  a datagram to the server (the first inputs have the client's true
 *      request: what stays outside the encryption may then change)
 *   1  several requests encrypted here under the client's key, each with
 *      a sequence number, a length and a plaintext from the input
 *   2  a datagram to the client as the response to its true request
 *   3  a response encrypted here under the server's key, the plaintext
 *      from the input
 *   4  a CoAP message read from the input, protected by the library and
 *      opened by the other side, as a request and as a response
 *
 * What must hold: nothing opens that was not made with the key, and then
 * the plaintext is the one that was encrypted; a sequence number opens
 * once, and not when it is 32 or more behind the highest (RFC 8613 7.4);
 * a refusal leaves the context as it was; what the library protects, it
 * opens to the same message.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/join/oscore.h>

#include "fuzz_common.h"

static const uint8_t TOKEN[2] = {0xAA, 0xBB};
static struct onrp_oscore client, server;
static struct onrp_oscore_bind bind0; /* of the true request */
static uint8_t req0[96], resp0[96], pt_req0[32], pt_resp0[32];
static size_t req0_len, resp0_len, pt_req0_len, pt_resp0_len;

static bool class_u(uint16_t num)
{
	return num == ONRP_COAP_OPT_URI_HOST || num == ONRP_COAP_OPT_URI_PORT ||
	       num == ONRP_COAP_OPT_PROXY_URI || num == ONRP_COAP_OPT_PROXY_SCHEME;
}

/* The plaintext of a message: its code, its options and its payload.
 * outside: the options that stay outside the encryption (RFC 8613 4.1,
 * class U) are left out, for a message that came with some. */
static size_t plaintext(const struct onrp_coap *m, bool outside, uint8_t *out, size_t cap)
{
	struct onrp_coap in = {.payload = m->payload, .payload_len = m->payload_len};
	int n;

	for (uint8_t i = 0; i < m->n_opt; i++) {
		if (!outside || !class_u(m->opt[i].num)) {
			in.opt[in.n_opt++] = m->opt[i];
		}
	}
	out[0] = m->code;
	n = onrp_coap_encode_body(&in, &out[1], cap - 1U);
	FUZZ_CHECK(n >= 0);
	return 1U + (size_t)n;
}

static void opened_is(const struct onrp_coap *m, bool outside, const uint8_t *pt, size_t pt_len)
{
	uint8_t back[ONRP_OSCORE_PT_MAX + 1U];

	FUZZ_CHECK(plaintext(m, outside, back, sizeof(back)) == pt_len);
	FUZZ_CHECK(memcmp(back, pt, pt_len) == 0);
}

/* Two requests' names for their response: kid and Partial IV. */
static bool same_bind(const struct onrp_oscore_bind *a, const struct onrp_oscore_bind *b)
{
	return a->kid_len == b->kid_len && memcmp(a->kid, b->kid, a->kid_len) == 0 &&
	       a->piv_len == b->piv_len && memcmp(a->piv, b->piv, a->piv_len) == 0;
}

static void setup(void)
{
	static const uint8_t secret[16] = "a master secret", salt[8] = "a salt";
	static const uint8_t id_c[] = {0x27}, id_s[] = {0x05}, path[] = "j";
	static const uint8_t body[] = {0xA1, 0x0F, 0x18, 0x40}; /* {15: 64} */
	struct onrp_coap m = {.type = ONRP_COAP_NON, .code = ONRP_COAP_POST, .mid = 7, .tkl = 2,
			      .token = {0xAA, 0xBB}, .payload = body, .payload_len = sizeof(body)};
	struct onrp_oscore c, s;

	FUZZ_CHECK(onrp_oscore_init(&client, secret, sizeof(secret), salt, sizeof(salt), id_c, 1,
				    id_s, 1) == 0);
	FUZZ_CHECK(onrp_oscore_init(&server, secret, sizeof(secret), salt, sizeof(salt), id_s, 1,
				    id_c, 1) == 0);
	c = client;
	s = server;
	FUZZ_CHECK(onrp_coap_add(&m, ONRP_COAP_OPT_URI_PATH, path, 1) == 0);
	FUZZ_CHECK(onrp_oscore_protect_request(&c, &m, req0, sizeof(req0), &req0_len, &bind0) == 0);
	pt_req0_len = plaintext(&m, false, pt_req0, sizeof(pt_req0));
	m.code = ONRP_COAP_CHANGED;
	m.n_opt = 0;
	FUZZ_CHECK(onrp_oscore_protect_response(&s, &bind0, &m, resp0, sizeof(resp0),
						&resp0_len) == 0);
	pt_resp0_len = plaintext(&m, false, pt_resp0, sizeof(pt_resp0));
}

static void to_server(const uint8_t *in, size_t len)
{
	uint8_t work[ONRP_OSCORE_PT_MAX];
	struct onrp_oscore s;
	struct onrp_oscore_bind bind;
	struct onrp_coap plain;
	const uint8_t *kid = NULL;
	size_t kid_len = 0;

	memcpy(&s, &server, sizeof(s));
	if (onrp_oscore_request_kid(in, len, &kid, &kid_len) == 0) {
		FUZZ_CHECK(kid_len <= ONRP_OSCORE_ID_MAX && fuzz_inside(kid, kid_len, in, len));
	}
	if (onrp_oscore_open_request(&s, in, len, work, sizeof(work), &plain, &bind) == 0) {
		opened_is(&plain, true, pt_req0, pt_req0_len);
		FUZZ_CHECK(s.rx_any && s.rx_high == 0U && same_bind(&bind, &bind0));
	} else {
		FUZZ_CHECK(memcmp(&s, &server, sizeof(s)) == 0);
	}
}

/* [number, flags, length, plaintext] as often as the input has them. */
static void requests(struct fuzz_in *in)
{
	uint64_t taken[16], high = 0;
	unsigned int n_taken = 0;
	struct onrp_oscore s, before;

	memcpy(&s, &server, sizeof(s));
	while (in->pos < in->len && n_taken < 16U) {
		uint8_t work[ONRP_OSCORE_PT_MAX], msg[ONRP_OSCORE_PT_MAX + 64U];
		struct onrp_oscore_bind bind;
		struct onrp_coap plain, body;
		uint64_t ssn = fuzz_u8(in);
		uint8_t flags = fuzz_u8(in);
		size_t pt_len, len;
		uint8_t *pt, *dgram;
		bool fresh = true, readable;
		int err;

		memcpy(&before, &s, sizeof(s));
		ssn |= (flags & 1U) != 0U ? (uint64_t)(flags >> 1) << 33 : 0U;
		pt = fuzz_take(in, fuzz_u8(in), &pt_len);
		len = fuzz_seal_request(&client, ssn, TOKEN, pt, pt_len, msg, sizeof(msg));
		dgram = fuzz_block(msg, len);
		for (unsigned int i = 0; i < n_taken; i++) {
			fresh = fresh && taken[i] != ssn;
		}
		fresh = fresh && (n_taken == 0U || ssn + 32U > high);
		readable = pt_len > 0U && onrp_coap_decode_body(&body, &pt[1], pt_len - 1U) == 0;
		err = onrp_oscore_open_request(&s, dgram, len, work, sizeof(work), &plain, &bind);
		if (fresh && readable) {
			FUZZ_CHECK(err == 0);
			opened_is(&plain, false, pt, pt_len);
			FUZZ_CHECK(memcmp(plain.token, TOKEN, 2) == 0 && plain.tkl == 2U);
			taken[n_taken++] = ssn;
			high = ssn > high ? ssn : high;
		} else {
			FUZZ_CHECK(err == (fresh ? -EBADMSG : -EPERM));
			FUZZ_CHECK(memcmp(&s, &before, sizeof(s)) == 0);
		}
		free(pt);
		free(dgram);
	}
}

/* must_open: made here with the key, around a plaintext that reads. */
static void to_client(const uint8_t *in, size_t len, const uint8_t *pt, size_t pt_len,
		      bool must_open)
{
	uint8_t work[ONRP_OSCORE_PT_MAX];
	struct onrp_oscore c;
	struct onrp_coap plain;
	int err;

	memcpy(&c, &client, sizeof(c));
	err = onrp_oscore_open_response(&c, &bind0, in, len, work, sizeof(work), &plain);
	FUZZ_CHECK(memcmp(&c, &client, sizeof(c)) == 0);
	FUZZ_CHECK(err == 0 || !must_open);
	if (err == 0) {
		opened_is(&plain, !must_open, pt, pt_len);
	}
}

static void same_message(const struct onrp_coap *a, const struct onrp_coap *b)
{
	FUZZ_CHECK(a->type == b->type && a->mid == b->mid && a->tkl == b->tkl);
	FUZZ_CHECK(memcmp(a->token, b->token, a->tkl) == 0 && a->n_opt == b->n_opt);
	FUZZ_CHECK(a->payload_len == b->payload_len);
	FUZZ_CHECK(a->payload_len == 0U || memcmp(a->payload, b->payload, a->payload_len) == 0);
	for (uint8_t i = 0; i < a->n_opt; i++) {
		FUZZ_CHECK(a->opt[i].num == b->opt[i].num && a->opt[i].len == b->opt[i].len);
		FUZZ_CHECK(a->opt[i].len == 0U ||
			   memcmp(a->opt[i].val, b->opt[i].val, a->opt[i].len) == 0);
	}
}

/* A message of the input through protect and open, both ways. */
static void there_and_back(const uint8_t *in, size_t len)
{
	uint8_t msg[ONRP_OSCORE_PT_MAX + 64U], work[ONRP_OSCORE_PT_MAX];
	struct onrp_oscore c = client, s = server;
	struct onrp_oscore_bind bind, bind_s;
	struct onrp_coap m, back;
	size_t n = 0;

	if (onrp_coap_decode(&m, in, len) != 0 || len > ONRP_OSCORE_PT_MAX ||
	    m.n_opt == ONRP_COAP_OPT_MAX || onrp_coap_find(&m, ONRP_COAP_OPT_OSCORE) != NULL) {
		return; /* the OSCORE option is added: one place stays free for it */
	}
	FUZZ_CHECK(onrp_oscore_protect_request(&c, &m, msg, sizeof(msg), &n, &bind) == 0);
	FUZZ_CHECK(n <= sizeof(msg) && c.ssn == client.ssn + 1U);
	FUZZ_CHECK(onrp_oscore_open_request(&s, msg, n, work, sizeof(work), &back, &bind_s) == 0);
	FUZZ_CHECK(same_bind(&bind, &bind_s) && back.code == m.code);
	same_message(&m, &back);
	FUZZ_CHECK(onrp_oscore_protect_response(&s, &bind_s, &m, msg, sizeof(msg), &n) == 0);
	FUZZ_CHECK(onrp_oscore_open_response(&c, &bind, msg, n, work, sizeof(work), &back) == 0);
	FUZZ_CHECK(back.code == m.code);
	same_message(&m, &back);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size, 0};
	uint8_t to = fuzz_u8(&in) % 5U;
	uint8_t msg[ONRP_OSCORE_PT_MAX + 64U];
	size_t len = 0, pt_len;
	uint8_t *rest;

	if (to == 1U) {
		requests(&in);
		return 0;
	}
	rest = fuzz_take(&in, ONRP_OSCORE_PT_MAX, &pt_len);
	if (to == 0U) {
		to_server(rest, pt_len);
	} else if (to == 2U) {
		to_client(rest, pt_len, pt_resp0, pt_resp0_len, false);
	} else if (to == 3U) {
		uint8_t *dgram;
		struct onrp_coap body;
		bool readable = pt_len > 0U && onrp_coap_decode_body(&body, &rest[1], pt_len - 1U) == 0;

		len = fuzz_seal_response(&server, &bind0, TOKEN, rest, pt_len, msg, sizeof(msg));
		dgram = fuzz_block(msg, len);
		to_client(dgram, len, rest, pt_len, readable);
		free(dgram);
	} else {
		there_and_back(rest, pt_len);
	}
	free(rest);
	return 0;
}

static void seed(const char *name, uint8_t to, const uint8_t *p, size_t n)
{
	uint8_t buf[1 + 128] = {to};

	memcpy(&buf[1], p, n);
	fuzz_seed(name, buf, 1U + n);
}

static void seeds(void)
{
	/* number 0, then the true request's plaintext; number 0 again; number 40 */
	uint8_t three[64] = {0, 0, (uint8_t)pt_req0_len};
	size_t n = 3U + pt_req0_len;

	memcpy(&three[3], pt_req0, pt_req0_len);
	memcpy(&three[n], three, n);
	memcpy(&three[2U * n], three, n);
	three[2U * n] = 40;
	seed("request", 0, req0, req0_len);
	seed("requests", 1, three, 3U * n);
	seed("response", 2, resp0, resp0_len);
	seed("response-plaintext", 3, pt_resp0, pt_resp0_len);
	seed("there-and-back", 4, req0, req0_len - 12U); /* a message without the option */
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	setup();
	fuzz_seeds(seeds);
	return 0;
}
