// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * EDHOC (RFC 9528) as OpenNR+ uses it (doc/architecture.org K1): method 3
 * (static Diffie-Hellman keys on both sides), cipher suite 2 (P-256,
 * AES-CCM-16-64-128, SHA-256, MAC length 8), credentials as CWT Claims
 * Sets (CCS, RFC 8392) with a COSE_Key, sent by value ('kccs', a first
 * join) or named by 'kid' (later joins). No message_4.
 *
 * External authorization data (EAD, RFC 9528 3.8): none is sent. In a
 * received message an item that is not critical (padding, label 0, is
 * one) is not used and not handed on, but it stays part of the message:
 * it is counted into the transcript hash and into MAC_2 / MAC_3 as the
 * sender counted it (5.3.2, 5.4.2). A critical item, which this side
 * cannot understand, ends the run with -EBADMSG. A received PLAINTEXT_2
 * or PLAINTEXT_3 with its EAD has at most 178 octets, the room of the
 * largest credential sent by value; a longer one is -EBADMSG too.
 *
 * Message driven: each call takes the peer's message and writes the
 * next one; nothing blocks, nothing is sent here. The Initiator is the
 * node, the Responder the join server:
 *
 *   I: onrp_edhoc_msg1()                     -> message_1
 *   R: onrp_edhoc_msg2(message_1)            -> message_2
 *   I: onrp_edhoc_msg3(message_2)            -> message_3, I done
 *   R: onrp_edhoc_finish(message_3)          R done
 *
 * Then onrp_edhoc_oscore() gives the OSCORE Master Secret and Salt
 * (RFC 9528 Appendix A.1); the OSCORE Sender ID is the peer's
 * connection identifier. Errors: -EBADMSG a malformed or unexpected
 * message, -EPERM a MAC or tag that does not verify or a credential
 * the callback refuses, -ENOTSUP a method or suite other than 3 / 2,
 * -ENOBUFS an output buffer too small, -EIO the crypto backend. After
 * an error the context is wiped and must be initialised again.
 */

#ifndef ONRP_JOIN_EDHOC_H_
#define ONRP_JOIN_EDHOC_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/join/crypto.h>

#define ONRP_EDHOC_METHOD   3U
#define ONRP_EDHOC_SUITE    2U
#define ONRP_EDHOC_CID_MAX  4U   /* connection identifier octets */
#define ONRP_EDHOC_KID_MAX  8U
#define ONRP_EDHOC_CRED_MAX 160U /* a CCS with a P-256 COSE_Key: about 100 */

/* How the peer named its credential in message_2 / message_3. */
struct onrp_edhoc_peer {
	const uint8_t *kid; /* by 'kid': look up a stored credential */
	size_t kid_len;
	const uint8_t *ccs; /* by value ('kccs'): a credential not seen before */
	size_t ccs_len;
};

/*
 * The peer's credential: by kid, copy the stored CCS into cred; by
 * value, decide whether a new one may be used (copy peer->ccs, or
 * refuse). 0 and *cred_len set, -ENOENT an unknown kid, -EPERM refused.
 * Called before the peer has proven its key: keep (pin) it only after
 * the exchange succeeded (onrp_edhoc_peer_cred()).
 */
typedef int (*onrp_edhoc_cred_cb)(void *user, const struct onrp_edhoc_peer *peer, uint8_t *cred,
				  size_t cap, size_t *cred_len);

struct onrp_edhoc_cfg {
	const uint8_t *sk; /* own static private key, 32 octets */
	const uint8_t *cred; /* own CCS, exactly as the peer gets it */
	size_t cred_len;
	const uint8_t *kid; /* the kid in that CCS's COSE_Key */
	size_t kid_len;
	bool by_value; /* send own credential by value, else by kid */
	onrp_edhoc_cred_cb peer_cred;
	void *user;
};

struct onrp_edhoc {
	const struct onrp_edhoc_cfg *cfg;
	uint8_t state;
	bool initiator;
	bool eph_given;
	const uint8_t *suites_i;
	size_t suites_len;
	uint8_t eph_sk[ONRP_JOIN_P256_LEN];
	uint8_t g_own[ONRP_JOIN_P256_LEN];
	uint8_t g_peer[ONRP_JOIN_P256_LEN];
	uint8_t c_own[ONRP_EDHOC_CID_MAX];
	uint8_t c_own_len;
	uint8_t c_peer[ONRP_EDHOC_CID_MAX];
	uint8_t c_peer_len;
	uint8_t th[ONRP_JOIN_HASH_LEN];
	uint8_t prk_2e[ONRP_JOIN_HASH_LEN];
	uint8_t prk_3e2m[ONRP_JOIN_HASH_LEN];
	uint8_t prk_4e3m[ONRP_JOIN_HASH_LEN];
	uint8_t prk_out[ONRP_JOIN_HASH_LEN];
	uint8_t peer_x[ONRP_JOIN_P256_LEN];
	uint8_t peer_y[ONRP_JOIN_P256_LEN];
	uint8_t peer_cred[ONRP_EDHOC_CRED_MAX];
	size_t peer_cred_len;
};

/*
 * What a Responder needs of a run between its message_2 and the
 * message_3 it waits for: about a fifth of the context, for a server
 * that waits for many at a time. It holds keys: memset() it when done.
 */
struct onrp_edhoc_half {
	uint8_t eph_sk[ONRP_JOIN_P256_LEN];
	uint8_t th[ONRP_JOIN_HASH_LEN];
	uint8_t prk_3e2m[ONRP_JOIN_HASH_LEN];
	uint8_t c_own[ONRP_EDHOC_CID_MAX];
	uint8_t c_own_len;
	uint8_t c_peer[ONRP_EDHOC_CID_MAX];
	uint8_t c_peer_len;
};

/* c_own: own connection identifier, 1..ONRP_EDHOC_CID_MAX octets; it
 * becomes the peer's OSCORE Sender ID (RFC 9528 A.1). */
int onrp_edhoc_init(struct onrp_edhoc *e, bool initiator, const struct onrp_edhoc_cfg *cfg,
		    const uint8_t *c_own, size_t c_own_len);

/* Tests: a fixed ephemeral private key instead of a random one, and
 * the Initiator's SUITES_I as encoded CBOR (default: the int 2). */
void onrp_edhoc_set_ephemeral(struct onrp_edhoc *e, const uint8_t sk[ONRP_JOIN_P256_LEN]);
void onrp_edhoc_set_suites(struct onrp_edhoc *e, const uint8_t *suites_i, size_t len);

int onrp_edhoc_msg1(struct onrp_edhoc *e, uint8_t *out, size_t cap, size_t *len);
int onrp_edhoc_msg2(struct onrp_edhoc *e, const uint8_t *msg1, size_t msg1_len, uint8_t *out,
		    size_t cap, size_t *len);
int onrp_edhoc_msg3(struct onrp_edhoc *e, const uint8_t *msg2, size_t msg2_len, uint8_t *out,
		    size_t cap, size_t *len);
int onrp_edhoc_finish(struct onrp_edhoc *e, const uint8_t *msg3, size_t msg3_len);

/* Responder: a run put away after onrp_edhoc_msg2(), and back into a
 * context (any, it is overwritten) for onrp_edhoc_finish(). Save:
 * -EBADMSG when e does not wait for a message_3. */
int onrp_edhoc_save(const struct onrp_edhoc *e, struct onrp_edhoc_half *h);
int onrp_edhoc_load(struct onrp_edhoc *e, const struct onrp_edhoc_cfg *cfg,
		    const struct onrp_edhoc_half *h);

/* After a successful exchange: */
bool onrp_edhoc_done(const struct onrp_edhoc *e);
/* The peer's credential, now proven (to pin at a first join). */
const uint8_t *onrp_edhoc_peer_cred(const struct onrp_edhoc *e, size_t *len);
/* The peer's connection identifier: our OSCORE Sender ID; our own is our
 * Recipient ID (RFC 9528 A.1). */
const uint8_t *onrp_edhoc_peer_cid(const struct onrp_edhoc *e, size_t *len);
/* EDHOC_Exporter (RFC 9528 4.2.1). */
int onrp_edhoc_exporter(const struct onrp_edhoc *e, uint8_t label, const uint8_t *ctx,
			size_t ctx_len, uint8_t *out, size_t len);
/* OSCORE Master Secret (16) and Master Salt (8), RFC 9528 A.1. */
int onrp_edhoc_oscore(const struct onrp_edhoc *e, uint8_t secret[16], uint8_t salt[8]);

/* Forget every key. */
void onrp_edhoc_wipe(struct onrp_edhoc *e);

/*
 * A CCS for a P-256 public key (RFC 9528 3.5.2):
 *   { 2: subject, 8: { 1: { 1: 2, 2: kid, -1: 1, -2: x, -3: y } } }
 * The length or a negative errno.
 */
int onrp_edhoc_ccs_build(const char *subject, const uint8_t *kid, size_t kid_len,
			 const uint8_t x[ONRP_JOIN_P256_LEN], const uint8_t y[ONRP_JOIN_P256_LEN],
			 uint8_t *out, size_t cap);
/* The public key and kid of such a CCS. */
int onrp_edhoc_ccs_parse(const uint8_t *ccs, size_t len, uint8_t x[ONRP_JOIN_P256_LEN],
			 uint8_t y[ONRP_JOIN_P256_LEN], const uint8_t **kid, size_t *kid_len);

/* A public key's fingerprint, the same on node, join server and cloud:
 * the first 16 octets of SHA-256(x || y). Shown to compare a key (the
 * operator's approval, a label), never used as a key. */
#define ONRP_EDHOC_FINGERPRINT_LEN 16U
int onrp_edhoc_fingerprint(const uint8_t x[ONRP_JOIN_P256_LEN], const uint8_t y[ONRP_JOIN_P256_LEN],
			   uint8_t out[ONRP_EDHOC_FINGERPRINT_LEN]);

#endif /* ONRP_JOIN_EDHOC_H_ */
