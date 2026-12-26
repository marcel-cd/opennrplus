// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server's answers (jrc.h, doc/join/protocol.org): message_1 →
 * message_2; the EDHOC + OSCORE request (RFC 9668) → the OSCORE context
 * and the first Join Response; a pending node's Join Request on that
 * context → another Join Response.
 */

#include <errno.h>
#include <string.h>

#include "jrc_priv.h"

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
int jrc_msg1(struct onrp_jrc *j, const struct jrc_from *f, const struct onrp_coap *req,
	     uint8_t *out, size_t cap, size_t *out_len)
{
	uint8_t m2[ONRP_COJP_MSG_MAX];
	size_t m2_len;
	struct onrp_coap resp;
	struct onrp_edhoc_half half;
	uint8_t c_r;
	int err;

	if (req->payload_len < 2U || req->payload[0] != 0xF5U) {
		jrc_event(j, f->peer, ONRP_JRC_EV_STRAY, -EBADMSG);
		return 0;
	}
	if (!jrc_wait_room(j, f)) { /* before the P-256 work */
		jrc_event(j, f->peer, ONRP_JRC_EV_BUSY, 0);
		return 0;
	}
	c_r = jrc_new_cid(j, f);
	err = onrp_edhoc_init(&j->run, false, &j->ecfg, &c_r, 1);
	if (err == 0) {
		err = onrp_edhoc_msg2(&j->run, &req->payload[1], req->payload_len - 1U, m2,
				      sizeof(m2), &m2_len);
	}
	if (err == 0) {
		err = onrp_edhoc_save(&j->run, &half);
	}
	onrp_edhoc_wipe(&j->run);
	if (err) { /* no place taken for it */
		jrc_event(j, f->peer, ONRP_JRC_EV_EDHOC_FAIL, err);
		return 0;
	}
	reply_head(j, req, &resp);
	resp.payload = m2;
	resp.payload_len = m2_len;
	err = onrp_coap_encode(&resp, out, cap);
	if (err >= 0) {
		jrc_wait_take(j, f)->edhoc = half;
		*out_len = (size_t)err;
		err = 0;
	}
	memset(&half, 0, sizeof(half));
	return err;
}

/* After message_3: the OSCORE context (RFC 9528 A.1: each side's Sender
 * ID is the other's connection identifier) and the node's identity. */
static int edhoc_done(const struct onrp_edhoc *e, struct onrp_jrc_node *node,
		      struct onrp_oscore *osc)
{
	uint8_t secret[16], salt[8];
	size_t cred_len, c_i_len;
	const uint8_t *cred = onrp_edhoc_peer_cred(e, &cred_len);
	const uint8_t *c_i = onrp_edhoc_peer_cid(e, &c_i_len);
	const uint8_t *kid;
	size_t kid_len;
	int err = onrp_edhoc_oscore(e, secret, salt);

	if (err == 0) {
		err = onrp_oscore_init(osc, secret, sizeof(secret), salt, sizeof(salt), c_i,
				       c_i_len, e->c_own, e->c_own_len);
	}
	if (err == 0) {
		err = onrp_edhoc_ccs_parse(cred, cred_len, node->x, node->y, &kid, &kid_len);
	}
	if (err == 0 && kid_len != ONRP_JRC_EUI64_LEN) {
		err = -EPERM;
	}
	if (err == 0) {
		memcpy(node->eui64, kid, ONRP_JRC_EUI64_LEN);
	}
	memset(secret, 0, sizeof(secret));
	memset(salt, 0, sizeof(salt));
	return err;
}

/* A Join Request on a proven context: admit() and the Join Response.
 * *pending: it asks again on this context; else the join is over. */
static int join(struct onrp_jrc *j, struct onrp_jrc_node *node, struct onrp_oscore *osc,
		const uint8_t *in, size_t len, bool *pending, uint8_t *out, size_t cap,
		size_t *out_len)
{
	uint8_t work[ONRP_OSCORE_PT_MAX], body[ONRP_COJP_RESP_MAX];
	struct onrp_coap req, resp_msg;
	struct onrp_oscore_bind bind;
	struct onrp_cojp_req jreq;
	struct onrp_cojp_resp resp;
	bool ok;
	int n, err = onrp_oscore_open_request(osc, in, len, work, sizeof(work), &req, &bind);

	if (err == 0 && (req.code != ONRP_COAP_POST || !onrp_cojp_is_join_path(&req))) {
		err = -ENOENT;
	}
	if (err == 0) {
		err = onrp_cojp_req_decode(req.payload, req.payload_len, &jreq);
	}
	if (err) { /* a replay, or a stranger's: what is there stays as it is */
		jrc_event(j, node->peer, ONRP_JRC_EV_STRAY, err);
		*pending = node->again;
		return 0;
	}
	if (jreq.hw_model != 0U) {
		node->hw_model = jreq.hw_model;
	}
	node->osc = osc;
	memset(&resp, 0, sizeof(resp));
	resp.status = ONRP_COJP_BLOCKED;
	j->cfg->admit(j->cfg->user, node, &resp);
	*pending = resp.status == ONRP_COJP_PENDING;
	ok = resp.status == ONRP_COJP_OK;
	n = onrp_cojp_resp_encode(&resp, body, sizeof(body));
	memset(&resp, 0, sizeof(resp)); /* the MAC keys */
	if (n < 0) {
		*pending = false;
		return n;
	}
	reply_head(j, &req, &resp_msg);
	resp_msg.payload = body;
	resp_msg.payload_len = (size_t)n;
	err = onrp_oscore_protect_response(osc, &bind, &resp_msg, out, cap, out_len);
	memset(body, 0, sizeof(body));
	*pending = *pending && err == 0;
	if (err == 0 && ok && j->cfg->joined != NULL) {
		j->cfg->joined(j->cfg->user, node, osc);
	}
	return err;
}

int jrc_msg3(struct onrp_jrc *j, const struct jrc_from *f, struct onrp_jrc_waiting *w,
	     const uint8_t *in, size_t len, uint8_t *out, size_t cap, size_t *out_len)
{
	uint8_t inner[ONRP_COJP_MSG_MAX];
	struct onrp_jrc_node node = {.peer = f->peer};
	struct onrp_oscore osc;
	const uint8_t *m3;
	size_t m3_len, inner_len;
	bool pending;
	int err;

	memset(&osc, 0, sizeof(osc));
	err = onrp_cojp_comb_split(in, len, &m3, &m3_len, inner, sizeof(inner), &inner_len);
	if (err) { /* no message_3 at all: anybody's octets, the run goes on */
		jrc_event(j, f->peer, ONRP_JRC_EV_STRAY, err);
		return 0;
	}
	err = onrp_edhoc_load(&j->run, &j->ecfg, &w->edhoc);
	if (err == 0) {
		err = onrp_edhoc_finish(&j->run, m3, m3_len);
	}
	if (err == 0) {
		err = edhoc_done(&j->run, &node, &osc);
	}
	onrp_edhoc_wipe(&j->run);
	if (err && w->at.via != f->via) {
		/* Not the path this run is on, and no proof: another pledge
		 * under the same name. The run goes on. */
		jrc_event(j, f->peer, ONRP_JRC_EV_STRAY, err);
		return 0;
	}
	if (err) { /* RFC 9528 5.4.3: the run is over */
		jrc_event(j, f->peer, ONRP_JRC_EV_EDHOC_FAIL, err);
		jrc_wait_free(w);
		return 0;
	}
	jrc_wait_free(w);
	jrc_wait_done(j, f);
	err = join(j, &node, &osc, inner, inner_len, &pending, out, cap, out_len);
	node.osc = NULL;
	if (pending) {
		struct onrp_jrc_session *s = jrc_session_take(j, f, &node);

		s->node = node;
		s->node.again = true; /* its next request */
		s->osc = osc;
	} else {
		jrc_session_done(j, &node); /* a new join starts with EDHOC again */
	}
	onrp_oscore_wipe(&osc);
	return err;
}

int jrc_again(struct onrp_jrc *j, const struct jrc_from *f, struct onrp_jrc_session *s,
	      const uint8_t *in, size_t len, uint8_t *out, size_t cap, size_t *out_len)
{
	bool pending;
	int err = join(j, &s->node, &s->osc, in, len, &pending, out, cap, out_len);

	s->node.osc = NULL;
	if (!pending) {
		jrc_session_free(s);
	} else if (*out_len > 0U) { /* it was the node: here, and over this path */
		s->at.ms = f->now_ms;
		s->at.via = f->via;
	}
	return err;
}
