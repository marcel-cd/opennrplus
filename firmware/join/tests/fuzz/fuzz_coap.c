// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the CoAP reader (src/coap/coap.c): the input as a
 * whole datagram (onrp_coap_decode()) and as options and payload alone
 * (onrp_coap_decode_body(), what OSCORE decrypts).
 *
 * What must hold: a message that is taken lies inside the input, with its
 * options in rising order; written again it is the input, octet for octet
 * (the reader takes one form only), and does not fit a buffer one octet
 * shorter.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/join/coap.h>

#include "fuzz_common.h"

static void inside(const struct onrp_coap *m, const uint8_t *in, size_t len)
{
	const uint8_t *last = in;

	FUZZ_CHECK(m->n_opt <= ONRP_COAP_OPT_MAX);
	for (uint8_t i = 0; i < m->n_opt; i++) {
		FUZZ_CHECK(fuzz_inside(m->opt[i].val, m->opt[i].len, in, len));
		FUZZ_CHECK(m->opt[i].val >= last);
		FUZZ_CHECK(i == 0U || m->opt[i].num >= m->opt[i - 1U].num);
		last = m->opt[i].val + m->opt[i].len;
		FUZZ_CHECK(onrp_coap_find(m, m->opt[i].num) != NULL);
	}
	if (m->payload != NULL) {
		FUZZ_CHECK(m->payload_len > 0U && m->payload > last);
		FUZZ_CHECK(m->payload + m->payload_len == in + len);
	} else {
		FUZZ_CHECK(m->payload_len == 0U);
	}
}

/* m written again: the len octets of in, and no room in len - 1. */
static void again(const struct onrp_coap *m, const uint8_t *in, size_t len, bool whole)
{
	uint8_t *out = malloc(len);
	int n = whole ? onrp_coap_encode(m, out, len) : onrp_coap_encode_body(m, out, len);

	FUZZ_CHECK(n >= 0 && (size_t)n == len && memcmp(out, in, len) == 0);
	if (len > 0U) {
		n = whole ? onrp_coap_encode(m, out, len - 1U)
			  : onrp_coap_encode_body(m, out, len - 1U);
		FUZZ_CHECK(n == -ENOBUFS);
	}
	free(out);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct onrp_coap m;

	memset(&m, 0xA5, sizeof(m)); /* nothing in it counts before the call */
	if (onrp_coap_decode(&m, data, size) == 0) {
		FUZZ_CHECK(m.tkl <= ONRP_COAP_TOKEN_MAX && size >= 4U + m.tkl && m.type <= 3U);
		FUZZ_CHECK(memcmp(m.token, &data[4], m.tkl) == 0);
		inside(&m, data, size);
		again(&m, data, size, true);
	}
	memset(&m, 0xA5, sizeof(m));
	if (onrp_coap_decode_body(&m, data, size) == 0) {
		inside(&m, data, size);
		again(&m, data, size, false);
	}
	return 0;
}

static void seeds(void)
{
	/* NON POST, token 2, Uri-Path ".well-known", "edhoc", a payload */
	static const uint8_t post[] = {0x52, 0x02, 0x00, 0x01, 0xAA, 0xBB, 0xBB, '.', 'w', 'e', 'l',
				       'l',  '-',  'k',  'n',  'o',  'w',  'n',	 0x05, 'e', 'd', 'h',
				       'o',  'c',  0xFF, 0xF5, 0x03, 0x02};
	/* ACK 2.04, token 8, an empty OSCORE option, a payload */
	static const uint8_t changed[] = {0x68, 0x44, 0x12, 0x34, 1,	2,    3,    4,
					  5,	6,    7,    8,	  0x90, 0xFF, 0xDE, 0xAD};
	/* CON GET, no token, option 13 + 7 with 13 octets, then one 269 further */
	static const uint8_t far[] = {0x40, 0x01, 0x00, 0x02, 0xDD, 0x07, 0x00, 'a', 'b', 'c',
				      'd',  'e',  'f',	'g',  'h',  'i',  'j',	'k', 'l', 'm',
				      0xE1, 0x00, 0x00, 'z'};
	/* options and a payload without a head, as OSCORE's plaintext has them */
	static const uint8_t body[] = {0xB1, 'j', 0x11, 0x3C, 0xFF, 0xA1, 0x0F, 0x18, 0x40};

	fuzz_seed("post", post, sizeof(post));
	fuzz_seed("changed", changed, sizeof(changed));
	fuzz_seed("far-options", far, sizeof(far));
	fuzz_seed("body", body, sizeof(body));
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	fuzz_seeds(seeds);
	return 0;
}
