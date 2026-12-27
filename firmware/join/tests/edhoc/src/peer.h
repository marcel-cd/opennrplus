// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A second EDHOC endpoint, for the tests only: written from the formulas
 * of RFC 9528 (method 3, cipher suite 2) on the crypto port and the CBOR
 * writer, with nothing of src/edhoc. It does what the library does not:
 * it sends external authorization data (EAD_1, EAD_2, EAD_3; RFC 9528
 * 3.8), and counts it into its MAC as the RFC has it, or leaves it out.
 *
 * It does not read the library's messages item by item: it works out
 * what the other side has to send and compares.
 *
 *   Initiator: peer_msg1()  ->  peer_msg3(message_2)
 *   Responder: peer_msg2(message_1)  ->  peer_finish(message_3)
 */

#ifndef PEER_H_
#define PEER_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One side as both sides know it. */
struct peer_side {
	const uint8_t *cred; /* CRED: its CCS */
	size_t cred_len;
	const uint8_t *id; /* ID_CRED as a PLAINTEXT carries it */
	size_t id_len;
	const uint8_t *idmap; /* ID_CRED as the map it stands for, in a MAC's context */
	size_t idmap_len;
	const uint8_t *x, *y; /* its static public key */
};

/* An EAD field to send: one or more items, as their CBOR octets. */
struct peer_ead {
	const uint8_t *p;
	size_t len;
	bool not_in_mac; /* sent, but left out of context_2 / context_3 */
};

struct peer {
	/* Set before the first call: */
	const struct peer_side *own, *other;
	const uint8_t *sk; /* own static private key */
	uint8_t eph[32]; /* own ephemeral private key */
	uint8_t c_own; /* own connection identifier: one octet, an int as CBOR */
	/* The run: */
	uint8_t c_i, c_r;
	uint8_t g_own[32], g_other[32];
	uint8_t th[32], prk_2e[32], prk_3e2m[32], prk_4e3m[32], prk_out[32];
};

/* message_1 = (3, SUITES_I, G_X, C_I, ? EAD_1); suites: SUITES_I as CBOR. */
int peer_msg1(struct peer *p, const uint8_t *suites, size_t suites_len, const uint8_t *ead1,
	      size_t ead1_len, uint8_t *out, size_t cap, size_t *len);
/* message_2 with ? EAD_2, to a message_1 without EAD_1. */
int peer_msg2(struct peer *p, const uint8_t *msg1, size_t msg1_len, const struct peer_ead *ead2,
	      uint8_t *out, size_t cap, size_t *len);
/* message_2 checked (-EPERM: not what the Responder had to send; it may
 * carry no EAD_2), then message_3 with ? EAD_3. */
int peer_msg3(struct peer *p, const uint8_t *msg2, size_t msg2_len, const struct peer_ead *ead3,
	      uint8_t *out, size_t cap, size_t *len);
/* message_3 checked (-EPERM as above; it may carry no EAD_3). */
int peer_finish(struct peer *p, const uint8_t *msg3, size_t msg3_len);
/* The OSCORE Master Secret of the finished run (RFC 9528 A.1). */
int peer_oscore_secret(const struct peer *p, uint8_t secret[16]);

#endif /* PEER_H_ */
