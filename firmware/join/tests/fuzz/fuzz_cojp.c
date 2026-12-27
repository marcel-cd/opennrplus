// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the CoJP readers (src/cojp/): the first octet says
 * which one gets the rest — the Join Request, the Join Response, the
 * Parameter Update, or the EDHOC + OSCORE request that is taken apart.
 *
 * What must hold: what a reader takes, the writer writes again within the
 * size the library keeps for it, and that reads back the same; a refused
 * update is all zero; message_3 of a request taken apart lies inside the
 * input, and put together again the request comes apart the same way.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/join/cojp.h>

#include "fuzz_common.h"

#define UPDATE_MAX 216U /* the Parameter Update's CBOR (member.c) */

static void request(const uint8_t *in, size_t len)
{
	struct onrp_cojp_req a, b;
	uint8_t buf[ONRP_COJP_REQ_MAX];
	int n;

	if (onrp_cojp_req_decode(in, len, &a) != 0) {
		return;
	}
	n = onrp_cojp_req_encode(&a, buf, sizeof(buf));
	FUZZ_CHECK(n > 0);
	FUZZ_CHECK(onrp_cojp_req_decode(buf, (size_t)n, &b) == 0 && a.hw_model == b.hw_model);
}

/* What a status carries (cojp.h); the other fields do not count. */
static bool same_response(const struct onrp_cojp_resp *a, const struct onrp_cojp_resp *b)
{
	if (a->status != b->status) {
		return false;
	}
	switch (a->status) {
	case ONRP_COJP_OK:
		return memcmp(a->mac_integrity_key, b->mac_integrity_key, ONRP_COJP_KEY_LEN) == 0 &&
		       memcmp(a->mac_cipher_key, b->mac_cipher_key, ONRP_COJP_KEY_LEN) == 0 &&
		       a->network_id == b->network_id && a->long_rd_id == b->long_rd_id &&
		       a->issued_at == b->issued_at &&
		       a->report_interval_s == b->report_interval_s && a->key_index == b->key_index;
	case ONRP_COJP_PENDING:
		return a->retry_after_s == b->retry_after_s;
	default:
		return strcmp(a->reason, b->reason) == 0;
	}
}

static void response(const uint8_t *in, size_t len)
{
	struct onrp_cojp_resp a, b;
	uint8_t buf[ONRP_COJP_RESP_MAX];
	int n;

	if (onrp_cojp_resp_decode(in, len, &a) != 0) {
		return;
	}
	FUZZ_CHECK((unsigned int)a.status <= ONRP_COJP_UNKNOWN);
	FUZZ_CHECK(memchr(a.reason, '\0', sizeof(a.reason)) != NULL);
	FUZZ_CHECK(a.key_index <= ONRP_COJP_KEY_INDEX_MAX);
	n = onrp_cojp_resp_encode(&a, buf, sizeof(buf));
	FUZZ_CHECK(n > 0);
	FUZZ_CHECK(onrp_cojp_resp_decode(buf, (size_t)n, &b) == 0 && same_response(&a, &b));
}

static void update(const uint8_t *in, size_t len)
{
	struct onrp_cojp_update a, b;
	uint8_t buf[UPDATE_MAX];
	int n;

	if (onrp_cojp_update_decode(in, len, &a) != 0) {
		FUZZ_CHECK(fuzz_all_zero(&a, sizeof(a)));
		return;
	}
	FUZZ_CHECK(a.key_index <= ONRP_COJP_KEY_INDEX_MAX && a.mac_cfg_len <= ONRP_COJP_MAC_CFG_MAX);
	FUZZ_CHECK(a.has_keys || a.seal || a.mac_cfg_len > 0U);
	n = onrp_cojp_update_encode(&a, buf, sizeof(buf));
	FUZZ_CHECK(n > 0);
	FUZZ_CHECK(onrp_cojp_update_decode(buf, (size_t)n, &b) == 0);
	FUZZ_CHECK(a.has_keys == b.has_keys && a.seal == b.seal && a.mac_cfg_len == b.mac_cfg_len);
	FUZZ_CHECK(memcmp(a.mac_cfg, b.mac_cfg, a.mac_cfg_len) == 0);
	if (a.has_keys || a.seal) { /* the index is theirs */
		FUZZ_CHECK(a.key_index == b.key_index);
	}
	if (a.has_keys) {
		FUZZ_CHECK(memcmp(a.mac_integrity_key, b.mac_integrity_key, ONRP_COJP_KEY_LEN) == 0);
		FUZZ_CHECK(memcmp(a.mac_cipher_key, b.mac_cipher_key, ONRP_COJP_KEY_LEN) == 0);
	}
}

/* The EDHOC + OSCORE request (RFC 9668), as the join server takes it. */
static void combined(const uint8_t *in, size_t len)
{
	uint8_t osc[ONRP_COJP_MSG_MAX], osc2[ONRP_COJP_MSG_MAX], *back;
	const uint8_t *m3 = NULL, *m3b = NULL;
	size_t m3_len = 0, m3b_len = 0, osc_len = 0, osc2_len = 0;
	struct onrp_coap m;
	int n;

	if (onrp_cojp_comb_split(in, len, &m3, &m3_len, osc, sizeof(osc), &osc_len) != 0) {
		return;
	}
	FUZZ_CHECK(fuzz_inside(m3, m3_len, in, len) && m3_len > 0U);
	FUZZ_CHECK(osc_len > 0U && osc_len <= sizeof(osc) && osc_len < len);
	FUZZ_CHECK(onrp_coap_decode(&m, osc, osc_len) == 0 && m.payload_len > 0U);
	FUZZ_CHECK(onrp_coap_find(&m, ONRP_COAP_OPT_EDHOC) == NULL);

	back = malloc(len);
	n = onrp_cojp_comb_build(osc, osc_len, m3, m3_len, back, len);
	if (onrp_coap_find(&m, ONRP_COAP_OPT_OSCORE) == NULL) {
		FUZZ_CHECK(n == -EINVAL);
	} else if (m3_len + m.payload_len > ONRP_COJP_MSG_MAX) {
		FUZZ_CHECK(n == -ENOBUFS);
	} else {
		FUZZ_CHECK(n > 0 && (size_t)n <= len);
		FUZZ_CHECK(onrp_cojp_comb_split(back, (size_t)n, &m3b, &m3b_len, osc2, sizeof(osc2),
						&osc2_len) == 0);
		FUZZ_CHECK(m3b_len == m3_len && memcmp(m3b, m3, m3_len) == 0);
		FUZZ_CHECK(osc2_len == osc_len && memcmp(osc2, osc, osc_len) == 0);
	}
	free(back);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static void (*const reader[])(const uint8_t *, size_t) = {request, response, update,
								  combined};
	uint8_t *in;

	if (size == 0U) {
		return 0;
	}
	in = fuzz_block(&data[1], size - 1U);
	reader[data[0] & 3U](in, size - 1U);
	free(in);
	return 0;
}

/* One taken message for each reader, made by the library's writers. */
static void seeds(void)
{
	struct onrp_cojp_resp ok = {.status = ONRP_COJP_OK, .network_id = 0x12345678U,
				    .long_rd_id = 0x0101U, .issued_at = 1764547200U,
				    .report_interval_s = 300U, .key_index = 2};
	struct onrp_cojp_resp no = {.status = ONRP_COJP_BLOCKED, .reason = "another key"};
	struct onrp_cojp_resp wait = {.status = ONRP_COJP_PENDING, .retry_after_s = 30};
	struct onrp_cojp_update up = {.has_keys = true, .key_index = 1, .seal = true,
				      .mac_cfg_len = 4, .mac_cfg = {0x08, 0x01, 0x10, 0x02}};
	const struct onrp_cojp_req req = {.hw_model = 64};
	/* POST, token 2, OSCORE option 09 00 20, EDHOC option, payload: message_3
	 * (a byte string of 3) and 9 octets of OSCORE ciphertext */
	static const uint8_t comb[] = {3,    0x52, 0x02, 0x00, 0x01, 0xAA, 0xBB, 0x93, 0x09,
				       0x00, 0x20, 0xC0, 0xFF, 0x43, 1,	   2,	 3,    9,
				       8,    7,	   6,	 5,    4,    3,	   2,	 1};
	uint8_t buf[1 + UPDATE_MAX] = {0};
	int n = onrp_cojp_req_encode(&req, &buf[1], sizeof(buf) - 1U);

	fuzz_seed("request", buf, 1U + (size_t)n);
	buf[0] = 1;
	memset(ok.mac_integrity_key, 0x11, sizeof(ok.mac_integrity_key));
	memset(ok.mac_cipher_key, 0x22, sizeof(ok.mac_cipher_key));
	n = onrp_cojp_resp_encode(&ok, &buf[1], sizeof(buf) - 1U);
	fuzz_seed("response-ok", buf, 1U + (size_t)n);
	n = onrp_cojp_resp_encode(&no, &buf[1], sizeof(buf) - 1U);
	fuzz_seed("response-blocked", buf, 1U + (size_t)n);
	n = onrp_cojp_resp_encode(&wait, &buf[1], sizeof(buf) - 1U);
	fuzz_seed("response-pending", buf, 1U + (size_t)n);
	buf[0] = 2;
	memset(up.mac_integrity_key, 0x33, sizeof(up.mac_integrity_key));
	memset(up.mac_cipher_key, 0x44, sizeof(up.mac_cipher_key));
	n = onrp_cojp_update_encode(&up, &buf[1], sizeof(buf) - 1U);
	fuzz_seed("update", buf, 1U + (size_t)n);
	fuzz_seed("combined", comb, sizeof(comb));
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	fuzz_seeds(seeds);
	return 0;
}
