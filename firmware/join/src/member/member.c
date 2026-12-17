// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The Parameter Update exchange (member.h, doc/join/protocol.org). */

#include <errno.h>
#include <string.h>

#include <onrp/join/coap.h>
#include <onrp/join/cojp.h>
#include <onrp/join/crypto.h>
#include <onrp/join/member.h>
#include <onrp/join/oscore.h>

/* {2: bstr16, 3: bstr16, 14: {2: bstr(160)}, 15: n, 16: 1}: 213. */
#define UPDATE_BODY_MAX (48U + 8U + ONRP_COJP_MAC_CFG_MAX)

int onrp_member_update_request(struct onrp_oscore *o, const struct onrp_cojp_update *u,
			       uint16_t mid, uint8_t *out, size_t cap, size_t *len,
			       struct onrp_oscore_bind *bind)
{
	uint8_t body[UPDATE_BODY_MAX];
	struct onrp_coap m;
	int n = onrp_cojp_update_encode(u, body, sizeof(body));
	int err = n < 0 ? n : 0;

	memset(&m, 0, sizeof(m));
	m.type = ONRP_COAP_NON; /* the link's DLC repeats; the join server asks again */
	m.code = ONRP_COAP_POST;
	m.mid = mid;
	m.tkl = 2U;
	if (err == 0) {
		err = onrp_join_random(m.token, m.tkl);
	}
	if (err == 0) {
		err = onrp_cojp_join_path(&m);
	}
	if (err == 0) {
		m.payload = body;
		m.payload_len = (size_t)n;
		err = onrp_oscore_protect_request(o, &m, out, cap, len, bind);
	}
	memset(body, 0, sizeof(body)); /* the keys */
	return err;
}

int onrp_member_update_answer(struct onrp_oscore *o, const struct onrp_oscore_bind *bind,
			      const uint8_t *in, size_t len)
{
	uint8_t work[ONRP_OSCORE_PT_MAX];
	struct onrp_coap plain;
	int err = onrp_oscore_open_response(o, bind, in, len, work, sizeof(work), &plain);

	if (err != 0) {
		return -EBADMSG;
	}
	return plain.code == ONRP_COAP_CHANGED       ? 0
	       : plain.code == ONRP_COAP_BAD_REQUEST ? -EACCES
						     : -EBADMSG;
}

int onrp_member_update_serve(struct onrp_oscore *o, const uint8_t *in, size_t len,
			     struct onrp_cojp_update *u, onrp_member_take_t take, void *ctx,
			     uint8_t *out, size_t cap, size_t *out_len)
{
	uint8_t work[ONRP_OSCORE_PT_MAX];
	struct onrp_coap req, resp;
	struct onrp_oscore_bind bind;
	int err = onrp_oscore_open_request(o, in, len, work, sizeof(work), &req, &bind);

	if (err != 0) {
		return err;
	}
	if (req.code != ONRP_COAP_POST || !onrp_cojp_is_join_path(&req)) {
		memset(work, 0, sizeof(work));
		return -ENOENT;
	}
	err = onrp_cojp_update_decode(req.payload, req.payload_len, u);
	memset(work, 0, sizeof(work)); /* the keys */
	if (err != 0) {
		return err;
	}
	memset(&resp, 0, sizeof(resp));
	resp.type = ONRP_COAP_NON;
	resp.mid = req.mid;
	resp.code = take == NULL || take(ctx, u) == 0 ? ONRP_COAP_CHANGED : ONRP_COAP_BAD_REQUEST;
	resp.tkl = req.tkl;
	memcpy(resp.token, req.token, req.tkl);
	return onrp_oscore_protect_response(o, &bind, &resp, out, cap, out_len);
}
