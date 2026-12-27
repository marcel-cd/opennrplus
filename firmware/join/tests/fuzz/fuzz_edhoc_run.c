// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A whole EDHOC exchange between an initiator and a responder of this
 * library (src/edhoc/), with what the API leaves to the caller taken from
 * the input: the length and content of both connection identifiers, of
 * both kids and of both credentials' subjects, each credential sent by
 * value or named by its kid, SUITES_I as one suite or as a list.
 *
 * What must hold: what one side writes the other reads. The exchange
 * ends for both with the same keys and each with the other's credential
 * and identifier; it only fails where a side names its credential by an
 * empty kid.
 */

#include <errno.h>
#include <string.h>

#include <onrp/join/cojp.h>
#include <onrp/join/edhoc.h>

#include "fuzz_common.h"

struct side {
	uint8_t sk[ONRP_JOIN_P256_LEN], cid[ONRP_EDHOC_CID_MAX], kid[ONRP_EDHOC_KID_MAX];
	uint8_t cred[ONRP_EDHOC_CRED_MAX];
	size_t cid_len, kid_len, cred_len;
	struct onrp_edhoc_cfg cfg;
	struct onrp_edhoc e;
	const struct side *peer;
};

/* By value: taken. By kid: the peer's, if it is the one this side knows. */
static int peer_cred(void *user, const struct onrp_edhoc_peer *peer, uint8_t *cred, size_t cap,
		     size_t *cred_len)
{
	const struct side *other = ((const struct side *)user)->peer;

	if (peer->ccs != NULL) {
		FUZZ_CHECK(peer->ccs_len == other->cred_len);
	} else if (peer->kid_len != other->kid_len ||
		   memcmp(peer->kid, other->kid, other->kid_len) != 0) {
		return -ENOENT;
	}
	FUZZ_CHECK(other->cred_len <= cap);
	memcpy(cred, other->cred, other->cred_len);
	*cred_len = other->cred_len;
	return 0;
}

/* false: the subject makes a credential longer than the library takes. */
static bool make(struct side *s, const struct side *peer, struct fuzz_in *in, bool by_value)
{
	char subject[96];
	uint8_t x[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN];
	size_t n = fuzz_u8(in) % sizeof(subject);
	int len;

	memset(s, 0, sizeof(*s));
	memset(subject, 's', n);
	subject[n] = '\0';
	s->cid_len = 1U + fuzz_u8(in) % ONRP_EDHOC_CID_MAX;
	s->kid_len = fuzz_u8(in) % (ONRP_EDHOC_KID_MAX + 1U);
	for (size_t i = 0; i < sizeof(s->cid); i++) {
		s->cid[i] = fuzz_u8(in);
	}
	for (size_t i = 0; i < sizeof(s->kid); i++) {
		s->kid[i] = fuzz_u8(in);
	}
	FUZZ_CHECK(onrp_join_p256_keygen(s->sk, x, y) == 0);
	len = onrp_edhoc_ccs_build(subject, s->kid, s->kid_len, x, y, s->cred, sizeof(s->cred));
	if (len < 0) {
		return false;
	}
	s->cred_len = (size_t)len;
	s->peer = peer;
	s->cfg = (struct onrp_edhoc_cfg){.sk = s->sk, .cred = s->cred, .cred_len = s->cred_len,
					 .kid = s->kid, .kid_len = s->kid_len,
					 .by_value = by_value, .peer_cred = peer_cred, .user = s};
	return true;
}

static void same_end(const struct side *a, const struct side *b)
{
	uint8_t ka[24], kb[24];
	size_t n = 0;
	const uint8_t *p = onrp_edhoc_peer_cred(&a->e, &n);

	FUZZ_CHECK(onrp_edhoc_done(&a->e));
	FUZZ_CHECK(n == b->cred_len && memcmp(p, b->cred, n) == 0);
	p = onrp_edhoc_peer_cid(&a->e, &n);
	FUZZ_CHECK(n == b->cid_len && memcmp(p, b->cid, n) == 0);
	FUZZ_CHECK(onrp_edhoc_oscore(&a->e, ka, &ka[16]) == 0);
	FUZZ_CHECK(onrp_edhoc_oscore(&b->e, kb, &kb[16]) == 0);
	FUZZ_CHECK(memcmp(ka, kb, sizeof(ka)) == 0);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static struct side i, r;
	struct fuzz_in in = {data, size, 0};
	uint8_t m1[64], m2[ONRP_COJP_MSG_MAX], m3[ONRP_COJP_MSG_MAX];
	size_t n1 = 0, n2 = 0, n3 = 0;
	uint8_t how = fuzz_u8(&in);
	uint8_t suites[3] = {0x82, fuzz_u8(&in) % 24U, ONRP_EDHOC_SUITE};
	bool empty_kid;
	int err;

	fuzz_random_seed(1);
	if (!make(&i, &r, &in, (how & 1U) != 0U) || !make(&r, &i, &in, (how & 2U) != 0U)) {
		return 0;
	}
	empty_kid = (!i.cfg.by_value && i.kid_len == 0U) || (!r.cfg.by_value && r.kid_len == 0U);
	FUZZ_CHECK(onrp_edhoc_init(&i.e, true, &i.cfg, i.cid, i.cid_len) == 0);
	FUZZ_CHECK(onrp_edhoc_init(&r.e, false, &r.cfg, r.cid, r.cid_len) == 0);
	if ((how & 4U) != 0U) {
		onrp_edhoc_set_suites(&i.e, suites, sizeof(suites));
	}
	FUZZ_CHECK(onrp_edhoc_msg1(&i.e, m1, sizeof(m1), &n1) == 0);
	FUZZ_CHECK(onrp_edhoc_msg2(&r.e, m1, n1, m2, sizeof(m2), &n2) == 0);
	err = onrp_edhoc_msg3(&i.e, m2, n2, m3, sizeof(m3), &n3);
	if (err == 0) {
		err = onrp_edhoc_finish(&r.e, m3, n3);
	}
	FUZZ_CHECK(empty_kid ? err == -EBADMSG : err == 0);
	if (err == 0) {
		same_end(&i, &r);
		same_end(&r, &i);
	}
	return 0;
}

static void seeds(void)
{
	/* how; a suite; then for each side: subject length, identifier length,
	 * kid length, 4 octets of identifier, 8 of kid */
	static const uint8_t by_value[] = {3, 0, 16, 0, 8, 0x05, 0, 0, 0, 0x12, 0x85, 0x67, 0x37, 0x87,
					   0x26, 0xf2, 0xb2, 3, 0, 1, 0x27, 0, 0, 0, 0x4A};
	static const uint8_t by_kid[] = {4, 6, 0, 3, 1, 0x40, 0x41, 0x42, 0x43, 0x05, 0, 0, 0, 0,
					 0, 0, 0, 80, 1, 8, 0x18, 0x19, 0x1A, 0x1B, 1, 2, 3, 4, 5, 6,
					 7, 8};

	fuzz_seed("by-value", by_value, sizeof(by_value));
	fuzz_seed("by-kid", by_kid, sizeof(by_kid));
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	fuzz_seeds(seeds);
	return 0;
}
