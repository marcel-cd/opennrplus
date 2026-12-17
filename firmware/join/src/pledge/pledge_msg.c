// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The pledge's messages (pledge.h, doc/join/protocol.org): message_1 to
 * the EDHOC resource (RFC 9528 A.2.1), message_3 with the first Join
 * Request (RFC 9668), later Join Requests, the Join Response.
 */

#include <errno.h>
#include <string.h>

#include "pledge_priv.h"

/* C_I: one octet, a CBOR unsigned integer (0x00..0x17); the join server
 * takes its C_R from the negative ones, so C_I != C_R (RFC 9528 A.1). */
#define C_I_COUNT 24U

static int new_token(struct onrp_pledge *p)
{
	return onrp_join_random(p->token, sizeof(p->token));
}

static void head(struct onrp_pledge *p, struct onrp_coap *m)
{
	memset(m, 0, sizeof(*m));
	m->type = ONRP_COAP_NON; /* the link's DLC repeats; the pledge's timer does the rest */
	m->code = ONRP_COAP_POST;
	m->mid = p->mid++;
	m->tkl = sizeof(p->token);
	memcpy(m->token, p->token, sizeof(p->token));
}

int pledge_msg1(struct onrp_pledge *p, uint8_t *out, size_t cap, size_t *len)
{
	uint8_t pl[1U + 64U], c_i;
	size_t m1_len;
	struct onrp_coap m;
	int err = onrp_join_random(&c_i, 1);

	c_i %= C_I_COUNT;
	if (err == 0) {
		err = new_token(p);
	}
	if (err == 0) {
		err = onrp_edhoc_init(&p->edhoc, true, &p->ecfg, &c_i, 1);
	}
	if (err == 0) {
		err = onrp_edhoc_msg1(&p->edhoc, &pl[1], sizeof(pl) - 1U, &m1_len);
	}
	if (err) {
		return err;
	}
	pl[0] = 0xF5; /* CBOR true: the client is the Initiator (RFC 9528 A.2.1) */
	head(p, &m);
	err = onrp_cojp_edhoc_path(&m);
	if (err) {
		return err;
	}
	m.payload = pl;
	m.payload_len = 1U + m1_len;
	err = onrp_coap_encode(&m, out, cap);
	if (err < 0) {
		return err;
	}
	*len = (size_t)err;
	return 0;
}

int pledge_request(struct onrp_pledge *p, uint8_t *out, size_t cap, size_t *len)
{
	uint8_t body[ONRP_COJP_REQ_MAX];
	const struct onrp_cojp_req req = {.hw_model = p->cfg->hw_model};
	struct onrp_coap m;
	int n = onrp_cojp_req_encode(&req, body, sizeof(body));
	int err = n < 0 ? n : new_token(p);

	if (err) {
		return err;
	}
	head(p, &m);
	err = onrp_cojp_join_path(&m);
	if (err) {
		return err;
	}
	m.payload = body;
	m.payload_len = (size_t)n;
	return onrp_oscore_protect_request(&p->osc, &m, out, cap, len, &p->bind);
}

/* The OSCORE context from EDHOC: own Sender ID = C_R, Recipient ID = C_I
 * (RFC 9528 A.1). */
static int context(struct onrp_pledge *p)
{
	uint8_t secret[16], salt[8];
	size_t c_r_len;
	const uint8_t *c_r = onrp_edhoc_peer_cid(&p->edhoc, &c_r_len);
	int err = onrp_edhoc_oscore(&p->edhoc, secret, salt);

	if (err == 0) {
		err = onrp_oscore_init(&p->osc, secret, sizeof(secret), salt, sizeof(salt), c_r,
				       c_r_len, p->edhoc.c_own, p->edhoc.c_own_len);
	}
	memset(secret, 0, sizeof(secret));
	memset(salt, 0, sizeof(salt));
	return err;
}

int pledge_msg2(struct onrp_pledge *p, const struct onrp_coap *m, uint8_t *out, size_t cap,
		size_t *len)
{
	uint8_t m3[ONRP_COJP_MSG_MAX], osc[ONRP_COJP_MSG_MAX];
	size_t m3_len, osc_len;
	int n, err = onrp_edhoc_msg3(&p->edhoc, m->payload, m->payload_len, m3, sizeof(m3),
				     &m3_len);

	if (err == 0) {
		err = context(p);
	}
	if (err == 0) {
		err = pledge_request(p, osc, sizeof(osc), &osc_len);
	}
	if (err) {
		return err;
	}
	n = onrp_cojp_comb_build(osc, osc_len, m3, m3_len, out, cap);
	if (n < 0) {
		return n;
	}
	*len = (size_t)n;
	return 0;
}

int pledge_response(struct onrp_pledge *p, const uint8_t *in, size_t len)
{
	uint8_t work[ONRP_OSCORE_PT_MAX];
	struct onrp_coap plain;
	int err = onrp_oscore_open_response(&p->osc, &p->bind, in, len, work, sizeof(work),
					    &plain);

	if (err == 0 && plain.code != ONRP_COAP_CHANGED) {
		err = -EBADMSG;
	}
	if (err == 0) {
		err = onrp_cojp_resp_decode(plain.payload, plain.payload_len, &p->resp);
	}
	memset(work, 0, sizeof(work));
	return err;
}
