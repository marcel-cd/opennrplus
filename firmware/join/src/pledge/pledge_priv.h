// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Pledge internals shared by pledge*.c (not an API). */

#ifndef ONRP_JOIN_PLEDGE_PRIV_H_
#define ONRP_JOIN_PLEDGE_PRIV_H_

#include <onrp/join/pledge.h>

/* A new EDHOC run: message_1 as POST /.well-known/edhoc. */
int pledge_msg1(struct onrp_pledge *p, uint8_t *out, size_t cap, size_t *len);
/* message_2 in: message_3 and the first Join Request out, together
 * (RFC 9668). -EACCES: the join server is not the pinned one. */
int pledge_msg2(struct onrp_pledge *p, const struct onrp_coap *m, uint8_t *out, size_t cap,
		size_t *len);
/* A Join Request on the OSCORE context. */
int pledge_request(struct onrp_pledge *p, uint8_t *out, size_t cap, size_t *len);
/* The Join Response, opened and decoded into p->resp. */
int pledge_response(struct onrp_pledge *p, const uint8_t *in, size_t len);

#endif /* ONRP_JOIN_PLEDGE_PRIV_H_ */
