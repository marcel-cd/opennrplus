// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * An EDHOC run between the library and the tests' own endpoint (peer.h),
 * which can send external authorization data: three key pairs with
 * their credentials, the run in both directions, and what must hold
 * after it.
 */

#ifndef TWO_SIDES_H_
#define TWO_SIDES_H_

#include <onrp/join/edhoc.h>

#include "peer.h"

/* A key pair, its credential and both ways to name it. */
struct who {
	uint8_t sk[32], x[32], y[32], kid;
	uint8_t cred[ONRP_EDHOC_CRED_MAX];
	uint8_t id_value[2U + ONRP_EDHOC_CRED_MAX]; /* {14: CCS} */
	uint8_t id_kid[4]; /* {4: h'kid'} */
	size_t cred_len;
	struct peer_side by_value, by_kid;
	struct onrp_edhoc_cfg cfg; /* as the library's side: by value */
};

/* node and net: the two sides of a join; big: a credential of the largest
 * size (ONRP_EDHOC_CRED_MAX). The library's side takes all three, sent
 * by value or named by kid. */
extern struct who node, net, big;

/* New key pairs for the three; once, before the tests. */
void two_sides_make(void);

/* The library as the Responder `net`; the peer as the Initiator `own`,
 * named `as` (own->by_value or own->by_kid), with EAD_1 and EAD_3 (NULL:
 * none). What the library said to the last message it got. */
int to_responder(struct onrp_edhoc *r, struct peer *p, const struct who *own,
		 const struct peer_side *as, const struct peer_ead *ead1,
		 const struct peer_ead *ead3);
/* The library as the Initiator `node`; the peer as the Responder `own`,
 * named `as`, with EAD_2. What the library said to message_2. */
int to_initiator(struct onrp_edhoc *i, struct peer *p, const struct who *own,
		 const struct peer_side *as, const struct peer_ead *ead2);

/* The library's side is through, holds the credential of `is` and has
 * the peer's keys: so the same TH_4. */
void same_keys(const struct onrp_edhoc *e, const struct peer *p, const struct who *is);
/* The library's run is over: no proven credential, no key left, nothing
 * to go on with. */
void nothing_kept(const struct onrp_edhoc *e);

#endif /* TWO_SIDES_H_ */
