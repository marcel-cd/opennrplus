// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
 *
 * Anybody can send a message_1, and the answer costs the join server two
 * P-256 multiplications and a place. So a pledge without a proof (no
 * valid message_3) holds little and not for long:
 *   - it waits in a small place of its own (cfg.waiting), for
 *     unproven_ms; at most two per pledge and path, of which the first
 *     stays and a third message_1 takes the second's;
 *   - nobody gives way for another: with every place taken a new
 *     message_1 gets no answer, and the pledge asks again (pledge.h,
 *     reply_ms). So a run that got its message_2 is never ended by a
 *     message_1 under another name or over another path. (Who uses a
 *     pledge's own name on its own path can end its run anyway, with a
 *     wrong message_3.) With more places than the host answers
 *     message_1s in unproven_ms they are never all taken, whoever sends
 *     however many: ONRP_JRC_WAITING for one that takes 0.65 s for each;
 *   - a node with a proven key that was told "pending" is in the other
 *     places (ONRP_JRC_SESSIONS): no message_1 ever takes one of those.
 * What may enter the caller's queue at all: jrc_door.h.
 */

#ifndef ONRP_JOIN_JRC_H_
#define ONRP_JOIN_JRC_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/join/cojp.h>
#include <onrp/join/edhoc.h>
#include <onrp/join/oscore.h>

#define ONRP_JRC_WAITING   140U /* places for a host that answers a message_1 in 0.65 s */
#define ONRP_JRC_PER_PEER  2U  /* of them, for one pledge */
#define ONRP_JRC_SESSIONS  4U  /* proven nodes told "pending": about 220 octets each */
#define ONRP_JRC_EUI64_LEN 8U

/* A node that proved its key in EDHOC, asking to join. */
struct onrp_jrc_node {
	uint64_t peer; /* how the radio names it (the caller's) */
	uint8_t eui64[ONRP_JRC_EUI64_LEN]; /* the kid of its credential */
	uint8_t x[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN];
	uint16_t hw_model; /* from the Join Request, 0: not given */
	bool again; /* a Join Request on a context that got "pending" before */
	/* The OSCORE context of this join, for the time of the call: what the
	 * caller stores for the Parameter Update (member.h) before it says
	 * "ok". The Join Response does not change it. */
	const struct onrp_oscore *osc;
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
	ONRP_JRC_EV_BUSY,       /* every place taken: peer's message_1 got no answer */
	ONRP_JRC_EV_STRAY,      /* a message without a session, or garbled */
};

/* Optional: what the log keeps besides admit() (doc/security.org (l)). */
typedef void (*onrp_jrc_event_cb)(void *user, uint64_t peer, enum onrp_jrc_event ev, int err);

/* Optional: the node got its "ok" and the Join Response is made; osc as
 * admit() had it. The context is wiped after the call. */
typedef void (*onrp_jrc_joined_cb)(void *user, const struct onrp_jrc_node *node,
				   const struct onrp_oscore *osc);

struct onrp_jrc_waiting;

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
	/* The places of the pledges that got message_2, n_waiting of them in
	 * the caller's memory, about 150 octets each: what an unproven run
	 * needs, wiped when it is over. ONRP_JRC_WAITING, or more for a
	 * faster host (above). */
	struct onrp_jrc_waiting *waiting;
	size_t n_waiting;
	/* A pledge's time from its message_1 to a valid message_3: 1.5
	 * times the pledges' reply_ms (pledge.h). A pledge waits reply_ms for
	 * message_2 and then starts over; its message_3 has as many octets
	 * and goes up twice as fast as message_2 came down (a segment every
	 * second instead of every other one), so the slowest join that still
	 * works is through after half of that again. */
	uint32_t unproven_ms;
	/* A pending node's context unused this long is over. */
	uint32_t session_ms;
};

/* A place taken: by whom, over which path, since when and for how long. */
struct onrp_jrc_place {
	bool used;
	uint32_t ms;
	uint32_t life_ms; /* its time is over this long after ms */
	uint32_t nth;     /* the how-manyth place taken: the order of a name's runs */
	uint64_t via, peer;
};

/* message_2 sent, nothing proved yet. */
struct onrp_jrc_waiting {
	struct onrp_jrc_place at; /* ms: of its message_1 */
	struct onrp_edhoc_half edhoc;
};

/* A proven node told "pending": it asks again with this context. */
struct onrp_jrc_session {
	struct onrp_jrc_place at; /* ms: of its last Join Request */
	struct onrp_jrc_node node;
	struct onrp_oscore osc;
};

struct onrp_jrc {
	const struct onrp_jrc_cfg *cfg;
	struct onrp_edhoc_cfg ecfg;
	uint8_t next_cid;
	uint32_t taken; /* places handed out so far */
	uint16_t mid;
	struct onrp_edhoc run; /* the message at hand; wiped after it */
	struct onrp_jrc_waiting *w; /* cfg->waiting */
	struct onrp_jrc_session s[ONRP_JRC_SESSIONS];
};

int onrp_jrc_init(struct onrp_jrc *j, const struct onrp_jrc_cfg *cfg);

/*
 * A CoAP message from the pledge `peer` that came over `via`: the router
 * that relayed it, 0 for the caller's own radio. Two pledges of one name
 * at two routers are two pledges until one proves its key. *out_len 0:
 * nothing to send back (a message refused or garbled: the pledge's timer
 * starts it over). 0, or -ENOBUFS when out is too small.
 */
int onrp_jrc_rx(struct onrp_jrc *j, uint64_t via, uint64_t peer, const uint8_t *in, size_t len,
		uint32_t now_ms, uint8_t *out, size_t cap, size_t *out_len);

/* The caller's own radio lost the pledge: what it waits with there goes.
 * A pending node keeps its context, it may come back over another link. */
void onrp_jrc_drop(struct onrp_jrc *j, uint64_t peer);

/* Pledges in the middle of a join, with a proof and without (the log, the
 * shell). */
unsigned int onrp_jrc_active(const struct onrp_jrc *j, uint32_t now_ms);

/* The places whose time is over are wiped: each holds its run's keys, and
 * the 32-bit clock comes round again after 49.7 days. onrp_jrc_rx() does
 * it before every message; a caller with a timer also calls it when the
 * time it returns is over. The ms until the next place's time is over,
 * 0: none in use. */
uint32_t onrp_jrc_sweep(struct onrp_jrc *j, uint32_t now_ms);

void onrp_jrc_wipe(struct onrp_jrc *j);

#endif /* ONRP_JOIN_JRC_H_ */
