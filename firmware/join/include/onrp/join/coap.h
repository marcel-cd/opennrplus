// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The CoAP (RFC 7252) the join needs: one message as a struct, encoded
 * and decoded whole. Options are kept in ascending number order (the
 * caller adds them so); values point into the caller's buffers. Plain C.
 */

#ifndef ONRP_JOIN_COAP_H_
#define ONRP_JOIN_COAP_H_

#include <stddef.h>
#include <stdint.h>

#define ONRP_COAP_OPT_MAX   6U
#define ONRP_COAP_TOKEN_MAX 8U

enum {
	ONRP_COAP_CON = 0,
	ONRP_COAP_NON = 1,
	ONRP_COAP_ACK = 2,
	ONRP_COAP_RST = 3,
};

#define ONRP_COAP_CODE(c, dd) ((uint8_t)(((c) << 5) | (dd)))
#define ONRP_COAP_GET         ONRP_COAP_CODE(0, 1)
#define ONRP_COAP_POST        ONRP_COAP_CODE(0, 2)
#define ONRP_COAP_CHANGED     ONRP_COAP_CODE(2, 4)
#define ONRP_COAP_BAD_REQUEST ONRP_COAP_CODE(4, 0)

#define ONRP_COAP_OPT_URI_HOST     3U
#define ONRP_COAP_OPT_URI_PORT     7U
#define ONRP_COAP_OPT_OSCORE       9U
#define ONRP_COAP_OPT_URI_PATH     11U
#define ONRP_COAP_OPT_CONTENT_FMT  12U
#define ONRP_COAP_OPT_PROXY_URI    35U
#define ONRP_COAP_OPT_PROXY_SCHEME 39U

struct onrp_coap_opt {
	uint16_t num;
	uint16_t len;
	const uint8_t *val;
};

struct onrp_coap {
	uint8_t type;
	uint8_t code;
	uint16_t mid;
	uint8_t tkl;
	uint8_t token[ONRP_COAP_TOKEN_MAX];
	uint8_t n_opt;
	struct onrp_coap_opt opt[ONRP_COAP_OPT_MAX];
	const uint8_t *payload; /* NULL or len 0: none */
	size_t payload_len;
};

/* Append an option (num >= the last one's); -ENOBUFS when full. */
int onrp_coap_add(struct onrp_coap *m, uint16_t num, const uint8_t *val, uint16_t len);
const struct onrp_coap_opt *onrp_coap_find(const struct onrp_coap *m, uint16_t num);

/* Options and payload only (no header): what OSCORE encrypts after the
 * code. The length or -ENOBUFS. */
int onrp_coap_encode_body(const struct onrp_coap *m, uint8_t *out, size_t cap);
int onrp_coap_decode_body(struct onrp_coap *m, const uint8_t *in, size_t len);

/* A whole datagram: header, token, options, payload. */
int onrp_coap_encode(const struct onrp_coap *m, uint8_t *out, size_t cap);
int onrp_coap_decode(struct onrp_coap *m, const uint8_t *in, size_t len);

#endif /* ONRP_JOIN_COAP_H_ */
