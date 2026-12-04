// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server's protocol (doc/join/protocol.org; doc/architecture.org
 * J2, J3, K1): EDHOC responder, OSCORE server, CoJP join resource, for
 * a few pledges at a time. Message driven like the rest of the library:
 * the caller hands in each CoAP message a pledge sent on the CoJP
 * endpoint and sends back what comes out. No OS, no storage: the
 * admission decision, the node registry and the log belong to the
 * caller (the gateway host), through two callbacks.
 *
 *   pledge                          onrp_jrc_rx()
 *   POST /.well-known/edhoc  ────►  message_2 (the network's credential
 *        true, message_1             by value), 2.04
 *   POST + EDHOC option      ────►  message_3 checked, OSCORE context,
 *        message_3, OSCORE           admit() with the node's proven key
 *        {POST /j Join Request}      ────► Join Response, OSCORE 2.04
 *   POST /j (OSCORE)         ────►  admit() again (a pending one)
 */

#ifndef ONRP_JOIN_JRC_H_
#define ONRP_JOIN_JRC_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/join/cojp.h>
#include <onrp/join/edhoc.h>
#include <onrp/join/oscore.h>

#define ONRP_JRC_SESSIONS 4U
#define ONRP_JRC_EUI64_LEN 8U

/* A node that proved its key in EDHOC, asking to join. */
struct onrp_jrc_node {
	uint64_t peer; /* how the radio names it (the caller's) */
	uint8_t eui64[ONRP_JRC_EUI64_LEN]; /* the kid of its credential */
	uint8_t x[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN];
	uint16_t hw_model; /* from the Join Request, 0: not given */
	bool again; /* a Join Request on a context that got "pending" before */
};

/*
 * The admission (J2): fill resp — status ok with the keys, Network ID,
 * Long RD ID and configuration; pending with retry_after_s; blocked or
 * unknown with a reason. Called for every Join Request; the same node
 * may come again (a pending one, or a lost answer and a new EDHOC).
 */
typedef void (*onrp_jrc_admit_cb)(void *user, const struct onrp_jrc_node *node,
				  struct onrp_cojp_resp *resp);

enum onrp_jrc_event {
	ONRP_JRC_EV_EDHOC_FAIL, /* message_1 or message_3 refused (err) */
	ONRP_JRC_EV_BUSY,       /* no free session for a new pledge */
	ONRP_JRC_EV_STRAY,      /* a message without a session, or garbled */
};

/* Optional: what the log keeps besides admit() (doc/security.org (l)). */
typedef void (*onrp_jrc_event_cb)(void *user, uint64_t peer, enum onrp_jrc_event ev, int err);

/* Optional: the node got its "ok" — the OSCORE context of its join, as
 * it is after the answer, to keep for the Parameter Update (member.h,
 * plan 5.5). The session is wiped after the call. */
typedef void (*onrp_jrc_joined_cb)(void *user, const struct onrp_jrc_node *node,
				   const struct onrp_oscore *osc);

struct onrp_jrc_cfg {
	/* The network's join key pair and credential (a CCS, sent by
	 * value: a pledge on its first join pins it). */
	const uint8_t *sk;
	const uint8_t *cred;
	size_t cred_len;
	const uint8_t *kid;
	size_t kid_len;
	onrp_jrc_admit_cb admit;
	onrp_jrc_event_cb event; /* or NULL */
	onrp_jrc_joined_cb joined; /* or NULL */
	void *user;
	uint32_t session_ms; /* a session unused this long is free again */
};

struct onrp_jrc_session {
	bool used;
	bool oscore; /* EDHOC done, the context set */
	bool pending; /* the last answer was "pending" */
	uint64_t peer;
	uint32_t last_ms;
	struct onrp_jrc_node node;
	struct onrp_edhoc edhoc;
	struct onrp_oscore osc;
};

struct onrp_jrc {
	const struct onrp_jrc_cfg *cfg;
	struct onrp_edhoc_cfg ecfg;
	uint8_t next_cid;
	uint16_t mid;
	struct onrp_jrc_session s[ONRP_JRC_SESSIONS];
};

int onrp_jrc_init(struct onrp_jrc *j, const struct onrp_jrc_cfg *cfg);

/*
 * A CoAP message from the pledge `peer`. *out_len 0: nothing to send
 * back (a message refused or garbled: the pledge's timer starts it
 * over). 0, or -ENOBUFS when out is too small.
 */
int onrp_jrc_rx(struct onrp_jrc *j, uint64_t peer, const uint8_t *in, size_t len,
		uint32_t now_ms, uint8_t *out, size_t cap, size_t *out_len);

/* The pledge left (released by the radio): its session goes. */
void onrp_jrc_drop(struct onrp_jrc *j, uint64_t peer);

/* Sessions in use (the log, the shell). */
unsigned int onrp_jrc_active(const struct onrp_jrc *j, uint32_t now_ms);

void onrp_jrc_wipe(struct onrp_jrc *j);

#endif /* ONRP_JOIN_JRC_H_ */
