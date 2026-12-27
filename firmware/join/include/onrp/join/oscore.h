// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OSCORE (RFC 8613) for the join: one security context per peer, from
 * EDHOC's Master Secret and Salt (RFC 9528 A.1), AES-CCM-16-64-128 and
 * HKDF-SHA-256 (the defaults), no ID Context. A client protects
 * requests (Partial IV from its Sender Sequence Number), a server
 * answers without a Partial IV (the request's nonce, RFC 8613 5.2).
 * Requests are checked against a 32-wide replay window (7.4).
 *
 * Options: Uri-Host, Uri-Port, Proxy-Uri, Proxy-Scheme stay outside
 * (class U, 4.1), every other option is encrypted (class E). The outer
 * code is POST for requests and 2.04 Changed for responses (4.2).
 *
 * Errors: -EBADMSG malformed, -EPERM wrong context / kid, a replay or
 * a tag that does not verify, -ENOTSUP an ID Context, -ENOBUFS a
 * buffer too small, -EIO the crypto backend.
 */

#ifndef ONRP_JOIN_OSCORE_H_
#define ONRP_JOIN_OSCORE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/join/coap.h>
#include <onrp/join/crypto.h>

#define ONRP_OSCORE_ID_MAX  7U /* AES-CCM-16-64-128: nonce 13 - 6 */
#define ONRP_OSCORE_PIV_MAX 5U
#define ONRP_OSCORE_PT_MAX  320U /* largest plaintext: code, options, payload */

struct onrp_oscore {
	uint8_t sender_key[ONRP_JOIN_AEAD_KEY];
	uint8_t recipient_key[ONRP_JOIN_AEAD_KEY];
	uint8_t common_iv[ONRP_JOIN_AEAD_NONCE];
	uint8_t sender_id[ONRP_OSCORE_ID_MAX];
	uint8_t sender_id_len;
	uint8_t recipient_id[ONRP_OSCORE_ID_MAX];
	uint8_t recipient_id_len;
	uint64_t ssn;       /* the next Sender Sequence Number */
	uint64_t rx_high;   /* replay window: highest request SSN taken */
	uint32_t rx_window; /* bit i: rx_high - i taken */
	bool rx_any;
};

/* A request as its response needs it: its kid and Partial IV. */
struct onrp_oscore_bind {
	uint8_t kid[ONRP_OSCORE_ID_MAX];
	uint8_t kid_len;
	uint8_t piv[ONRP_OSCORE_PIV_MAX];
	uint8_t piv_len;
};

/* Derive the context (RFC 8613 3.2). salt may be empty; an empty ID is NULL or any
 * pointer, with the length 0. */
int onrp_oscore_init(struct onrp_oscore *o, const uint8_t *secret, size_t secret_len,
		     const uint8_t *salt, size_t salt_len, const uint8_t *sender_id,
		     size_t sender_id_len, const uint8_t *recipient_id, size_t recipient_id_len);

/* Client: protect a plain request into a CoAP datagram. */
int onrp_oscore_protect_request(struct onrp_oscore *o, const struct onrp_coap *plain,
				uint8_t *out, size_t cap, size_t *len,
				struct onrp_oscore_bind *bind);
/* Server: verify a request; the plain message points into work. */
int onrp_oscore_open_request(struct onrp_oscore *o, const uint8_t *in, size_t len, uint8_t *work,
			     size_t work_cap, struct onrp_coap *plain,
			     struct onrp_oscore_bind *bind);
/* Server: protect the response to bind's request. */
int onrp_oscore_protect_response(struct onrp_oscore *o, const struct onrp_oscore_bind *bind,
				 const struct onrp_coap *plain, uint8_t *out, size_t cap,
				 size_t *len);
/* Client: verify the response to bind's request. */
int onrp_oscore_open_response(struct onrp_oscore *o, const struct onrp_oscore_bind *bind,
			      const uint8_t *in, size_t len, uint8_t *work, size_t work_cap,
			      struct onrp_coap *plain);

/* The kid of a protected request, before any key: which context. */
int onrp_oscore_request_kid(const uint8_t *in, size_t len, const uint8_t **kid, size_t *kid_len);

void onrp_oscore_wipe(struct onrp_oscore *o);

#endif /* ONRP_JOIN_OSCORE_H_ */
