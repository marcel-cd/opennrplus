// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's messages after its join (doc/architecture.org
 * K2, C1): the join server hands it what it lacks — a MAC key pair, the
 * switch to it, the network's MAC configuration — in a Parameter Update
 * (POST /j over the OSCORE context of the join, the roles turned: the
 * join server is the client, RFC 9031 8.4.2), the member answers 2.04, or
 * 4.00 for a configuration it refuses. onrp_member_plan() decides what a
 * member gets.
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

#include <stdbool.h>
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
 * -EACCES: 4.00 (its configuration refused); -EBADMSG: not the answer to
 * it, or another code. */
int onrp_member_update_answer(struct onrp_oscore *o, const struct onrp_oscore_bind *bind,
			      const uint8_t *in, size_t len);

/*
 * Member: a request from the join server. 0: an update, u filled, take(ctx,
 * u) asked — 0: taken, 2.04; an error: refused, 4.00 — and the answer in
 * out. -ENOENT: another resource or method (no answer); otherwise not
 * opened (another context, a replay, garbled): ignored.
 */
typedef int (*onrp_member_take_t)(void *ctx, const struct onrp_cojp_update *u);
int onrp_member_update_serve(struct onrp_oscore *o, const uint8_t *in, size_t len,
			     struct onrp_cojp_update *u, onrp_member_take_t take, void *ctx,
			     uint8_t *out, size_t cap, size_t *out_len);

/*
 * What a member gets next (K2 three phases, C1). The
 * network: the newest pair the members must hold (the next one while it
 * is handed out, else the sealing one), the pair the gateways seal with,
 * the configuration's version (0: none from the cloud). The member: what
 * the join server knows it holds, seals with and runs
 * (ONRP_MEMBER_NONE: unknown). The update to send: keys (the newest pair;
 * to seal with at once when the gateways already do), the switch, the
 * configuration; nothing: up to date.
 */
#define ONRP_MEMBER_NONE 0xFFU
struct onrp_member_net {
	uint8_t newest;
	uint8_t seal;
	uint32_t cfg_version;
};
struct onrp_member_state {
	uint8_t hold;
	uint8_t seal;
	uint32_t cfg_version;
};
struct onrp_member_plan {
	bool keys;
	bool seal;
	bool cfg;
	uint8_t key_index; /* of the keys, or the pair to seal with */
};
/* true: something to send. */
bool onrp_member_plan(const struct onrp_member_net *net, const struct onrp_member_state *st,
		      struct onrp_member_plan *out);
/* After its 2.04 (taken) or 4.00 (refused: not sent again): st as the
 * member now has it. */
void onrp_member_planned(const struct onrp_member_net *net, const struct onrp_member_plan *p,
			 struct onrp_member_state *st);
/* Another pair comes under key_index (a key change that starts over, or
 * the index's next turn: there are four): a member that has the pair from
 * before does not have this one. st no longer names the index, so that
 * the member gets the pair (it takes it over the one it has); true if st
 * named it. */
bool onrp_member_forget(struct onrp_member_state *st, uint8_t key_index);

/*
 * A member's join record as octets: what a join server needs to
 * send this member changes — the OSCORE context of its join (RFC 8613 3.1:
 * the keys, the Common IV, the IDs; 7.2.1 the Sender Sequence Number; 7.4
 * the replay window) and what the member holds. The join server that has
 * it hands it on to the one that serves the member next. Format 1,
 * ONRP_MEMBER_RECORD_LEN octets, integers little-endian, no padding:
 *
 *    0  format (1)
 *    1  Sender Key (16)             17  Recipient Key (16)
 *   33  Common IV (13)
 *   46  Sender ID: length, 7 octets (zero after it)
 *   54  Recipient ID: length, 7 octets
 *   62  Sender Sequence Number, the next one (8)
 *   70  replay window: the highest number taken (8), its bits (4),
 *       whether any was taken (1)
 *   83  Key Index it holds, 84 seals with (ONRP_MEMBER_NONE: unknown)
 *   85  configuration version it runs (4)
 *
 * It holds the context's keys: never into a log.
 */
#define ONRP_MEMBER_RECORD_FORMAT 1U
#define ONRP_MEMBER_RECORD_LEN    89U
#define ONRP_MEMBER_RECORD_MAX    128U /* what its carriers take */

/* Into out: its length, or -ENOBUFS, -EINVAL (an ID longer than a context has). */
int onrp_member_record_export(const struct onrp_oscore *o, const struct onrp_member_state *st,
			      uint8_t *out, size_t cap);
/* 0; -ENOTSUP: another format; -EBADMSG: another length, or a value no
 * context has. o and st are then zeroed. */
int onrp_member_record_import(const uint8_t *in, size_t len, struct onrp_oscore *o,
			      struct onrp_member_state *st);

#endif /* ONRP_JOIN_MEMBER_H_ */
