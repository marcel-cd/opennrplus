// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The pledge's side of the join (doc/join/protocol.org; doc/architecture.org
 * K1): EDHOC initiator with the node's key pair, then the CoJP Join
 * Request over OSCORE, asked again while the answer is "pending".
 * Message driven: the caller sends what comes out on the CoJP endpoint,
 * hands in what arrives there, and calls onrp_pledge_tick() when
 * onrp_pledge_due() says so. No OS, no storage.
 *
 * Trust on first use: without a pinned key the pledge takes the join
 * server's credential and, once joined, onrp_pledge_network_key() gives
 * it to the caller to pin; with a pinned key any other is refused
 * (a joined node joins only its own network again).
 */

#ifndef ONRP_JOIN_PLEDGE_H_
#define ONRP_JOIN_PLEDGE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/join/cojp.h>
#include <onrp/join/edhoc.h>
#include <onrp/join/oscore.h>

/* Most seconds a "pending" answer may ask the pledge to wait: matches
 * join.retry_after_s and keeps due_ms within the signed 32-bit ms clock. */
#define ONRP_PLEDGE_RETRY_MAX_S 65535U

struct onrp_pledge_cfg {
	/* The node's key pair and credential (a CCS, kid = its EUI-64),
	 * always sent by value. */
	const uint8_t *sk;
	const uint8_t *cred;
	size_t cred_len;
	const uint8_t *kid;
	size_t kid_len;
	/* The network's join key from an earlier join, or NULL: first use. */
	const uint8_t *pin_x;
	const uint8_t *pin_y;
	uint16_t hw_model;   /* in the Join Request */
	uint32_t reply_ms;   /* no answer this long: EDHOC starts over */
	uint8_t attempts;    /* EDHOC runs before giving up */
};

enum onrp_pledge_state {
	ONRP_PLEDGE_IDLE = 0,
	ONRP_PLEDGE_EDHOC,   /* message_1 sent, waiting for message_2 */
	ONRP_PLEDGE_JOIN,    /* a Join Request sent */
	ONRP_PLEDGE_PENDING, /* "pending": asks again at onrp_pledge_due() */
	ONRP_PLEDGE_JOINED,  /* "ok": onrp_pledge_response() has it all */
	ONRP_PLEDGE_REFUSED, /* "blocked" / "unknown_eui64" */
	ONRP_PLEDGE_FAILED,  /* no answer after all attempts (-ETIMEDOUT), or
			      * another network's key (-EACCES): onrp_pledge_error() */
};

struct onrp_pledge {
	const struct onrp_pledge_cfg *cfg;
	struct onrp_edhoc_cfg ecfg;
	enum onrp_pledge_state state;
	uint8_t attempt;
	int err;
	uint32_t due_ms;
	uint16_t mid;
	uint8_t token[2];
	struct onrp_edhoc edhoc;
	struct onrp_oscore osc;
	struct onrp_oscore_bind bind;
	struct onrp_cojp_resp resp;
	uint8_t net_x[ONRP_JOIN_P256_LEN], net_y[ONRP_JOIN_P256_LEN];
};

/* Start a join: message_1 into out. 0 or an error. */
int onrp_pledge_start(struct onrp_pledge *p, const struct onrp_pledge_cfg *cfg,
		      uint32_t now_ms, uint8_t *out, size_t cap, size_t *len);

/*
 * A message from the join server. The next one to send into out
 * (*len 0: none). Not this exchange's (another token), not opened, or
 * garbled: ignored, the timer stays. 0 or -ENOBUFS.
 */
int onrp_pledge_rx(struct onrp_pledge *p, const uint8_t *in, size_t in_len, uint32_t now_ms,
		   uint8_t *out, size_t cap, size_t *len);

/* The timers: EDHOC again after reply_ms without an answer, the Join
 * Request again when a pending answer said so. Same out as rx. */
int onrp_pledge_tick(struct onrp_pledge *p, uint32_t now_ms, uint8_t *out, size_t cap,
		     size_t *len);

/* When onrp_pledge_tick() is next needed (in a waiting state). */
uint32_t onrp_pledge_due(const struct onrp_pledge *p);

enum onrp_pledge_state onrp_pledge_state(const struct onrp_pledge *p);
int onrp_pledge_error(const struct onrp_pledge *p);
/* The last Join Response (JOINED, PENDING, REFUSED). */
const struct onrp_cojp_resp *onrp_pledge_response(const struct onrp_pledge *p);
/* The OSCORE context of the join (JOINED, until the wipe): to keep for
 * the Parameter Update (member.h). */
const struct onrp_oscore *onrp_pledge_oscore(const struct onrp_pledge *p);

/* The join server's public key (JOINED): to pin. */
int onrp_pledge_network_key(const struct onrp_pledge *p, uint8_t x[ONRP_JOIN_P256_LEN],
			    uint8_t y[ONRP_JOIN_P256_LEN]);
const char *onrp_pledge_state_str(enum onrp_pledge_state s);

/* Keys and state cleared (call when done with it). */
void onrp_pledge_wipe(struct onrp_pledge *p);

#endif /* ONRP_JOIN_PLEDGE_H_ */
