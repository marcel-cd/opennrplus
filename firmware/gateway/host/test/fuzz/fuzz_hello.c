// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The answers to the gateway's hello with random input, through the
 * firmware's own files: the request and the answer (cloud/hello_ask.c),
 * what an "added" leaves on file (enrol_store.c, enrol_pin.c,
 * enrol_broker.c), where the hello goes and what follows from the answer
 * (hello_where.c, hello_check.c, hello_offer.c). Whoever answers at an
 * address may send anything; only the gateway's own cloud can make a
 * certificate that its pin allows.
 *
 * The input: the gateway as the answers find it (1: bit 0 added to its
 * cloud, 1 it has nodes, 2-3 its cloud's address — as it is, https and
 * typed, another, none —, 4 a cloud is announced in the LAN, 5 a person
 * typed an address and a code, 6 the hello task's round and not a check,
 * 7 a person accepted the cloud in the LAN), then up to three answers in
 * the order asked. Each: how (1: 0 nobody there, even the octets as they
 * are — length 2, octets —, odd made here), and for a made one: state and
 * code (1), certificate and chain (1), port (2), the broker's host
 * (length 1, text), the proof (length 1, octets), then octets of it
 * changed (count 1, each place 2 and bits 1). */

#include <string.h>

#include "fuzz_common.h"
#include "hello.h"
#include "hello_priv.h"
#include "hello_world.h"
#include "identity.h"
#include "pb_encode.h"

static hello_ask_t *s_ask;
static struct h_gateway s_added; /* added by its cloud, a moment ago */

/* An answer made here: any state, one of the known certificates. */
static void made(struct fuzz_in *in, struct h_answer *a)
{
	static const char *const code[4] = {H_CODE, "GW-07", "", "X"};
	static onrp_cloud_HelloResponse r;
	uint8_t what = fuzz_u8(in), cert = fuzz_u8(in);
	pb_ostream_t out = pb_ostream_from_buffer(a->body, sizeof(a->body));
	size_t n;

	memset(&r, 0, sizeof(r));
	r.state = (onrp_cloud_HelloResponse_State)(what & 7U);
	strlcpy(r.gateway_code, code[(what >> 3) & 3U], sizeof(r.gateway_code));
	r.has_enrol = (what & 0x80U) == 0U;
	h_enrol(&r.enrol, cert % H_LEAVES, (cert >> 4) % 3);
	r.enrol.broker_port = fuzz_u16(in);
	n = fuzz_bytes(in, (uint8_t *)r.enrol.broker_host, fuzz_u8(in) % sizeof(r.enrol.broker_host));
	if (n == 0U) {
		strlcpy(r.enrol.broker_host, "192.168.1.10", sizeof(r.enrol.broker_host));
		r.enrol.broker_port = r.enrol.broker_port != 0U ? r.enrol.broker_port : 8883U;
	}
	r.replaced_proof.size = (pb_size_t)fuzz_bytes(
		in, r.replaced_proof.bytes, fuzz_u8(in) % (sizeof(r.replaced_proof.bytes) + 1U));
	FUZZ_CHECK(pb_encode(&out, onrp_cloud_HelloResponse_fields, &r));
	a->len = out.bytes_written;
	for (unsigned int k = fuzz_u8(in) % 4U; k > 0U && a->len > 0U; k--) {
		a->body[fuzz_u16(in) % a->len] ^= fuzz_u8(in);
	}
}

static void answers(struct fuzz_in *in)
{
	memset(h_answer, 0, sizeof(h_answer));
	for (int i = 0; i < H_ANSWERS && in->left > 0U; i++) {
		struct h_answer *a = &h_answer[i];
		uint8_t how = fuzz_u8(in);

		a->there = how != 0U;
		a->status = (how & 0x80U) != 0U ? 100 + 4 * (how & 0x7FU) : 200;
		if ((how & 1U) != 0U) {
			made(in, a);
		} else if (how != 0U) {
			a->len = fuzz_bytes(in, a->body, fuzz_u16(in) % (sizeof(a->body) + 1U));
		}
	}
}

/* hello_where.c forgets the cloud it found in the LAN, hello_offer.c what
 * was offered and accepted: a round in which nobody answers. */
static void forget(void)
{
	hello_round_t r;

	memset(&H, 0, sizeof(H));
	memset(h_answer, 0, sizeof(h_answer));
	H.lan = true;
	hello_round(s_ask, false, &r);
	FUZZ_CHECK(r.answer == HELLO_ANSWER_NONE);
	hello_offer_clear();
}

static void input(const uint8_t *data, size_t size);

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	static const uint8_t new_added[] = {0x50, 1, 1, 0, 0xb3, 0x22, 0, 0, 0};
	hello_round_t r;

	(void)argc;
	(void)argv;
	h_pki_load();
	s_ask = hello_ask_new();
	FUZZ_CHECK(s_ask != NULL);
	/* A new gateway without nodes, its cloud in the LAN: added. */
	forget();
	h_answer[0].there = true;
	h_answer[0].status = 200;
	made(&(struct fuzz_in){(const uint8_t *)"\x01", 1}, &h_answer[0]);
	H.asked = 0;
	hello_round(s_ask, false, &r);
	FUZZ_CHECK(r.answer == HELLO_ANSWER_ADDED && identity_is_enrolled() && identity_has_pin());
	FUZZ_CHECK(strcmp(H.fp, h_fp(H_LEAF)) == 0 && strcmp(H.url, H_LAN_URL) == 0);
	s_added = H;
	/* An input's answers reach the hellos in their order: the octets of
	 * seed-new-added (a new gateway, its cloud in the LAN, "added" as the
	 * first answer) end as that name says, with one hello. */
	input(new_added, sizeof(new_added));
	FUZZ_CHECK(H.asked == 1U && identity_is_enrolled() && identity_has_pin());
	FUZZ_CHECK(strcmp(H.fp, h_fp(H_LEAF)) == 0 && strcmp(H.url, H_LAN_URL) == 0);
	return 0;
}

/* What must hold after any answers. chosen: a person named the address
 * that was asked. */
static void after(const struct h_gateway *was, bool chosen)
{
	bool pinned = was->chain[0] != '\0';
	char own[CLOUD_HOST_MAX];

	/* Never half a certificate; with one, a code and a broker's address
	 * the MQTT client can be built with. */
	FUZZ_CHECK((H.cert[0] != '\0') == (H.fp[0] != '\0'));
	FUZZ_CHECK(H.cert[0] == '\0' || (H.code[0] != '\0' && enrol_broker_ok(H.host, H.port)));
	if (pinned) {
		/* It belongs to its cloud: the pin stays, and a certificate on
		 * file is one of that cloud's for this gateway's key and name. */
		FUZZ_CHECK(strcmp(H.chain, was->chain) == 0);
		FUZZ_CHECK(H.cert[0] == '\0' || ((strcmp(H.fp, h_fp(H_LEAF)) == 0 ||
						  strcmp(H.fp, h_fp(H_LEAF2)) == 0) &&
						 strcmp(H.code, H_CODE) == 0));
	} else if (H.chain[0] != '\0') {
		/* A first cloud: with nodes only one a person named. */
		FUZZ_CHECK(was->nodes == 0U || chosen);
	}
	/* Its network goes only with its cloud's proof, which nobody else
	 * can make; "not listed" counts from its own cloud's address only. */
	FUZZ_CHECK(H.replaced == 0U);
	cloud_url_host(was->url, own, sizeof(own));
	FUZZ_CHECK(H.unlisted == 0U || was->url[0] == '\0' || strcmp(H.unlisted_host, own) == 0);
	/* An address typed by a person, or an https one, does not give way
	 * to one found in the LAN. */
	if (was->url[0] != '\0' && (cloud_url_is_https(was->url) || was->url_given) && !chosen) {
		FUZZ_CHECK(strcmp(H.url, H_LAN_URL) != 0 || strcmp(was->url, H_LAN_URL) == 0);
	}
}

/* After whatever came: its own cloud's next answer is taken. */
static void honest(void)
{
	memset(h_answer, 0, sizeof(h_answer));
	h_answer[0].there = true;
	h_answer[0].status = 200;
	made(&(struct fuzz_in){(const uint8_t *)"\x01\x01", 2}, &h_answer[0]);
	H.asked = 0;
	H.unlisted = 0;
	hello_check_run(s_ask);
	FUZZ_CHECK(identity_is_enrolled() && strcmp(H.fp, h_fp(H_LEAF2)) == 0);
	FUZZ_CHECK(strcmp(H.code, H_CODE) == 0 && strcmp(H.host, "192.168.1.10") == 0);
}

/* One input: the gateway, the answers, a round or a check, and what must
 * hold after. The gateway is left as the answers left it. */
static void input(const uint8_t *data, size_t size)
{
	static const char *const url[4] = {NULL, H_HTTPS_URL, H_OTHER_URL, ""};
	struct fuzz_in in = {data, size};
	uint8_t how = fuzz_u8(&in);
	struct h_gateway was;
	hello_round_t r;
	bool chosen;

	/* As after a start: nothing said before, the same random numbers. */
	hello_ask_free(s_ask);
	s_ask = hello_ask_new();
	FUZZ_CHECK(s_ask != NULL);
	h_random_begin();
	forget();
	if ((how & 1U) != 0U) {
		H = s_added;
	}
	H.nodes = (how & 2U) != 0U ? 2U : 0U;
	if (url[(how >> 2) & 3U] != NULL) {
		strlcpy(H.url, url[(how >> 2) & 3U], sizeof(H.url));
		H.url_given = ((how >> 2) & 3U) == 1U;
	}
	H.lan = (how & 0x10U) != 0U;
	H.pair = (how & 0x20U) != 0U;
	chosen = (how & 0x40U) != 0U && H.pair;
	if ((how & 0x80U) != 0U && hello_accept(H_LAN_URL) == ESP_OK) {
		chosen = chosen || (how & 0x40U) != 0U;
	}
	H.pair = (how & 0x20U) != 0U; /* accepting made it forget the typed one */
	answers(&in);
	H.asked = 0; /* the first hello gets the first answer */
	H.writes = 0;
	was = H;
	if ((how & 0x40U) != 0U) {
		hello_round(s_ask, true, &r);
	} else {
		hello_check_run(s_ask);
	}
	after(&was, chosen);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	input(data, size);
	if (H.chain[0] != '\0' && strcmp(H.chain, s_added.chain) == 0 && H.url[0] != '\0') {
		honest();
	}
	return 0;
}
