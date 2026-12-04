// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's messages after its join (plan 5.5, doc/architecture.org K2):
 * the join server hands it the next MAC key pair in a Parameter Update
 * (POST /j over the OSCORE context of the join, the roles turned: the
 * join server is the client, RFC 9031 8.4.2), the member answers 2.04.
 *
 * Both sides keep the context of the join (struct onrp_oscore, from
 * onrp_pledge_oscore() and the join server's joined() callback).
 * Storing it is the caller's, after each call that changed it (the
 * sender's sequence number, the receiver's replay window): a context
 * that went back after a reset would repeat a nonce (RFC 8613 B.1).
 * No OS, no storage, like the rest of the library.
 */

#ifndef ONRP_JOIN_MEMBER_H_
#define ONRP_JOIN_MEMBER_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/join/cojp.h>
#include <onrp/join/oscore.h>

/* Join server: the update as a protected CoAP request into out; bind
 * (and the token in it) for the answer. 0 or an error. */
int onrp_member_update_request(struct onrp_oscore *o, const struct onrp_cojp_update *u,
			       uint16_t mid, uint8_t *out, size_t cap, size_t *len,
			       struct onrp_oscore_bind *bind);

/* Join server: the member's answer to bind's request. 0: 2.04 (taken);
 * -EBADMSG: not the answer to it, or another code. */
int onrp_member_update_answer(struct onrp_oscore *o, const struct onrp_oscore_bind *bind,
			      const uint8_t *in, size_t len);

/*
 * Member: a request from the join server. 0: an update, u filled and its
 * 2.04 in out. -ENOENT: another resource or method (no answer);
 * otherwise not opened (another context, a replay, garbled): ignored.
 */
int onrp_member_update_serve(struct onrp_oscore *o, const uint8_t *in, size_t len,
			     struct onrp_cojp_update *u, uint8_t *out, size_t cap,
			     size_t *out_len);

#endif /* ONRP_JOIN_MEMBER_H_ */
