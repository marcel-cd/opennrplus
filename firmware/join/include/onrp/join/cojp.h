// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * CoJP (RFC 9031) Join Request and Join Response as OpenNR+ carries them
 * inside OSCORE (doc/cloud/cojp.org, doc/join/protocol.org), and the CoAP
 * pieces of the join exchange: the EDHOC resource (RFC 9528 A.2) and the
 * EDHOC + OSCORE request (RFC 9668).
 *
 * The Join Response is a CBOR map with integer keys; a key keeps its
 * meaning for good (5, 6, 7, 9, 12 reserved).
 */

#ifndef ONRP_JOIN_COJP_H_
#define ONRP_JOIN_COJP_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/join/coap.h>

#define ONRP_COAP_OPT_EDHOC   21U /* RFC 9668 3.1, empty, class U */
#define ONRP_COJP_KEY_LEN     16U
#define ONRP_COJP_KEY_INDEX_MAX 3U /* TS 103 636-4 6.4.3.1: Key Index, 2 bits */
#define ONRP_COJP_REASON_MAX  31U
#define ONRP_COJP_REQ_MAX     16U /* the Join Request's CBOR */
#define ONRP_COJP_RESP_MAX    96U /* the Join Response's CBOR: an ok one is about 61 */
#define ONRP_COJP_MSG_MAX     256U /* a CoAP message of the join: one CVG SDU */

enum onrp_cojp_status {
	ONRP_COJP_OK = 0,
	ONRP_COJP_PENDING,
	ONRP_COJP_BLOCKED,
	ONRP_COJP_UNKNOWN, /* "unknown_eui64" */
};

/* Join Request: {15: hw_model} (OpenNR+; RFC 9031 8.4.1 allows {}). */
struct onrp_cojp_req {
	uint16_t hw_model; /* 0: not sent */
};

struct onrp_cojp_resp {
	enum onrp_cojp_status status;
	/* ok: MAC security mode 1 (TS 103 636-4 5.9.1), Network ID (4.2.3.1),
	 * the node's Long RD ID (4.2.3.2), unix seconds (0: the join server
	 * had no time), configuration by unicast (C1, 0: not given). */
	uint8_t mac_integrity_key[ONRP_COJP_KEY_LEN];
	uint8_t mac_cipher_key[ONRP_COJP_KEY_LEN];
	uint32_t network_id;
	uint32_t long_rd_id;
	uint64_t issued_at;
	uint32_t report_interval_s;
	uint8_t key_index; /* of the MAC keys (6.4.3.1, K2); key 15, absent: 0 */
	/* pending: when to ask again */
	uint32_t retry_after_s;
	/* errors, optional */
	char reason[ONRP_COJP_REASON_MAX + 1U];
};

/* Encode: the CBOR length, or -ENOBUFS / -EINVAL. */
int onrp_cojp_req_encode(const struct onrp_cojp_req *req, uint8_t *out, size_t cap);
int onrp_cojp_resp_encode(const struct onrp_cojp_resp *resp, uint8_t *out, size_t cap);

/* Decode: 0 or -EBADMSG. Unknown keys are skipped; an ok response
 * without its keys, Network ID or Long RD ID is -EBADMSG. */
int onrp_cojp_req_decode(const uint8_t *in, size_t len, struct onrp_cojp_req *req);
int onrp_cojp_resp_decode(const uint8_t *in, size_t len, struct onrp_cojp_resp *resp);

/*
 * The Parameter Update (plan 5.5, 4.5d-3; K2, C1; RFC 9031 8.4.2 in our
 * CBOR map): the join server's POST /j to a member over the OSCORE context
 * of its join, what the member lacks (doc/cloud/cojp.org):
 *  - a MAC key pair and its Key Index {2, 3, 15}: hold it;
 *  - the switch {15, 16: 1}: seal with that pair from now on (K2: the old
 *    one is dropped after the grace);
 *  - the network's MAC configuration {14: {2: onrp.cfg.MacConfig}}, at
 *    most ONRP_COJP_MAC_CFG_MAX octets so that the update fits one
 *    message (Claude 2026-12-05: about 40 changed fields; more belongs in
 *    the settings file).
 * The member answers 2.04, or 4.00 for a configuration it refuses.
 */
#define ONRP_COJP_MAC_CFG_MAX 160U

struct onrp_cojp_update {
	bool has_keys;
	uint8_t mac_integrity_key[ONRP_COJP_KEY_LEN];
	uint8_t mac_cipher_key[ONRP_COJP_KEY_LEN];
	uint8_t key_index; /* of the keys, or the pair to seal with */
	bool seal;
	uint16_t mac_cfg_len; /* 0: no configuration */
	uint8_t mac_cfg[ONRP_COJP_MAC_CFG_MAX];
};

int onrp_cojp_update_encode(const struct onrp_cojp_update *u, uint8_t *out, size_t cap);
/* -EBADMSG: keys without both halves or without their index, a switch
 * without its index, a configuration too long, or nothing (u then
 * zeroed). */
int onrp_cojp_update_decode(const uint8_t *in, size_t len, struct onrp_cojp_update *u);

const char *onrp_cojp_status_str(enum onrp_cojp_status s);

/* The EDHOC resource: Uri-Path ".well-known", "edhoc" added to m. */
int onrp_cojp_edhoc_path(struct onrp_coap *m);
/* m names the EDHOC resource. */
bool onrp_cojp_is_edhoc_path(const struct onrp_coap *m);
/* Uri-Path "j", the CoJP join resource (RFC 9031 8.1). */
int onrp_cojp_join_path(struct onrp_coap *m);
bool onrp_cojp_is_join_path(const struct onrp_coap *m);

/*
 * RFC 9668 3.2: an OSCORE request (as onrp_oscore_protect_request() made
 * it, in `osc`) becomes the EDHOC + OSCORE request: the EDHOC option
 * added, message_3 in front of the OSCORE payload. Into out; its length.
 */
int onrp_cojp_comb_build(const uint8_t *osc, size_t osc_len, const uint8_t *msg3,
			 size_t msg3_len, uint8_t *out, size_t cap);
/*
 * The other way: from an EDHOC + OSCORE request, message_3 (pointing
 * into `in`) and the plain OSCORE request (into out, its length in
 * *osc_len). -ENOENT: no EDHOC option (a plain OSCORE request).
 */
int onrp_cojp_comb_split(const uint8_t *in, size_t len, const uint8_t **msg3,
			 size_t *msg3_len, uint8_t *out, size_t cap, size_t *osc_len);

#endif /* ONRP_JOIN_COJP_H_ */
