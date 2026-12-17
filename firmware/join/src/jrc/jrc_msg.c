// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server's answers (jrc.h, doc/join/protocol.org): message_1 →
 * message_2; the EDHOC + OSCORE request (RFC 9668) → the OSCORE context
 * and the first Join Response; a later Join Request on that context →
 * another Join Response.
 */

#include <errno.h>
#include <string.h>

#include "jrc_priv.h"

/* C_R: one octet, a CBOR negative integer (0x20..0x37), so it never
 * equals a pledge's C_I (0x00..0x17, pledge.c): RFC 9528 A.1 wants
 * C_I != C_R, as they become the OSCORE Sender IDs. */
#define C_R_FIRST 0x20U
#define C_R_COUNT 24U

/* The answer's head: piggybacked on a CON request, else NON. */
static void reply_head(struct onrp_jrc *j, const struct onrp_coap *req, struct onrp_coap *resp)
{
	memset(resp, 0, sizeof(*resp));
	resp->type = req->type == ONRP_COAP_CON ? ONRP_COAP_ACK : ONRP_COAP_NON;
	resp->mid = req->type == ONRP_COAP_CON ? req->mid : j->mid++;
	resp->code = ONRP_COAP_CHANGED;
	resp->tkl = req->tkl;
	memcpy(resp->token, req->token, req->tkl);
}

/* RFC 9528 A.2.1: the payload is CBOR true, then message_1. */
int jrc_msg1(struct onrp_jrc *j, uint64_t peer, const struct onrp_coap *req, uint32_t now_ms,
	     uint8_t *out, size_t cap, size_t *out_len)
{
	uint8_t m2[ONRP_COJP_MSG_MAX];
	size_t m2_len;
	struct onrp_coap resp;
	struct onrp_jrc_session *s;
	uint8_t c_r = (uint8_t)(C_R_FIRST + j->next_cid++ % C_R_COUNT);
	int err;

	if (req->payload_len < 2U || req->payload[0] != 0xF5U) {
		jrc_event(j, peer, ONRP_JRC_EV_STRAY, -EBADMSG);
		return 0;
	}
	s = jrc_take(j, peer, now_ms);
	if (s == NULL) {
		jrc_event(j, peer, ONRP_JRC_EV_BUSY, -EBUSY);
		return 0;
	}
	err = onrp_edhoc_init(&s->edhoc, false, &j->ecfg, &c_r, 1);
	if (err == 0) {
		err = onrp_edhoc_msg2(&s->edhoc, &req->payload[1], req->payload_len - 1U, m2,
				      sizeof(m2), &m2_len);
	}
	if (err) {
		jrc_event(j, peer, ONRP_JRC_EV_EDHOC_FAIL, err);
		jrc_free(s);
		return 0;
	}
	reply_head(j, req, &resp);
	resp.payload = m2;
	resp.payload_len = m2_len;
	err = onrp_coap_encode(&resp, out, cap);
	if (err < 0) {
		jrc_free(s);
		return err;
	}
	*out_len = (size_t)err;
	return 0;
}

/* After message_3: the OSCORE context (RFC 9528 A.1: each side's Sender
 * ID is the other's connection identifier) and the node's identity. */
static int edhoc_done(struct onrp_jrc_session *s)
{
	uint8_t secret[16], salt[8];
	size_t cred_len, c_i_len;
	const uint8_t *cred = onrp_edhoc_peer_cred(&s->edhoc, &cred_len);
	const uint8_t *c_i = onrp_edhoc_peer_cid(&s->edhoc, &c_i_len);
	const uint8_t *kid;
	size_t kid_len;
	int err = onrp_edhoc_oscore(&s->edhoc, secret, salt);

	if (err == 0) {
		err = onrp_oscore_init(&s->osc, secret, sizeof(secret), salt, sizeof(salt), c_i,
				       c_i_len, s->edhoc.c_own, s->edhoc.c_own_len);
	}
	if (err == 0) {
		err = onrp_edhoc_ccs_parse(cred, cred_len, s->node.x, s->node.y, &kid, &kid_len);
	}
	if (err == 0 && kid_len != ONRP_JRC_EUI64_LEN) {
		err = -EPERM;
	}
	if (err == 0) {
		memcpy(s->node.eui64, kid, ONRP_JRC_EUI64_LEN);
		s->oscore = true;
	}
	memset(secret, 0, sizeof(secret));
	memset(salt, 0, sizeof(salt));
	return err;
}

int jrc_msg3(struct onrp_jrc *j, struct onrp_jrc_session *s, const uint8_t *in, size_t len,
	     uint8_t *out, size_t cap, size_t *out_len)
{
	uint8_t osc[ONRP_COJP_MSG_MAX];
	const uint8_t *m3;
	size_t m3_len, osc_len;
	int err;

	if (s->oscore) { /* EDHOC is over: a message_3 again is not taken */
		jrc_event(j, s->peer, ONRP_JRC_EV_STRAY, -EALREADY);
		return 0;
	}
	err = onrp_cojp_comb_split(in, len, &m3, &m3_len, osc, sizeof(osc), &osc_len);
	if (err == 0) {
		err = onrp_edhoc_finish(&s->edhoc, m3, m3_len);
	}
	if (err == 0) {
		err = edhoc_done(s);
	}
	if (err) {
		jrc_event(j, s->peer, ONRP_JRC_EV_EDHOC_FAIL, err);
		jrc_free(s);
		return 0;
	}
	return jrc_join(j, s, osc, osc_len, out, cap, out_len);
}

int jrc_join(struct onrp_jrc *j, struct onrp_jrc_session *s, const uint8_t *in, size_t len,
	     uint8_t *out, size_t cap, size_t *out_len)
{
	uint8_t work[ONRP_OSCORE_PT_MAX], body[ONRP_COJP_RESP_MAX];
	struct onrp_coap req, resp_msg;
	struct onrp_oscore_bind bind;
	struct onrp_cojp_req jreq;
	struct onrp_cojp_resp resp;
	int n, err = onrp_oscore_open_request(&s->osc, in, len, work, sizeof(work), &req, &bind);

	if (err == 0 && (req.code != ONRP_COAP_POST || !onrp_cojp_is_join_path(&req))) {
		err = -ENOENT;
	}
	if (err == 0) {
		err = onrp_cojp_req_decode(req.payload, req.payload_len, &jreq);
	}
	if (err) {
		jrc_event(j, s->peer, ONRP_JRC_EV_STRAY, err);
		return 0;
	}
	if (jreq.hw_model != 0U) {
		s->node.hw_model = jreq.hw_model;
	}
	s->node.again = s->pending;
	memset(&resp, 0, sizeof(resp));
	resp.status = ONRP_COJP_BLOCKED;
	j->cfg->admit(j->cfg->user, &s->node, &resp);

	bool pending = resp.status == ONRP_COJP_PENDING;
	bool ok = resp.status == ONRP_COJP_OK;

	n = onrp_cojp_resp_encode(&resp, body, sizeof(body));
	memset(&resp, 0, sizeof(resp)); /* the MAC keys */
	if (n < 0) {
		jrc_free(s);
		return n;
	}
	reply_head(j, &req, &resp_msg);
	resp_msg.payload = body;
	resp_msg.payload_len = (size_t)n;
	err = onrp_oscore_protect_response(&s->osc, &bind, &resp_msg, out, cap, out_len);
	memset(body, 0, sizeof(body));
	if (err == 0 && ok && j->cfg->joined != NULL) {
		j->cfg->joined(j->cfg->user, &s->node, &s->osc);
	}
	s->pending = err == 0 && pending;
	if (err || !s->pending) {
		jrc_free(s); /* ok, refused: a new join starts with EDHOC again */
	}
	return err;
}
