// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The CoJP relay endpoint's message (ONRP_CVG_EP_COJP_RELAY, plan
 * 4.5d-2): a router passes a pledge's join messages to the join server
 * and the answers back — the Join Proxy of RFC 9031, stateless: each
 * message names its pledge.
 *
 *   pledge EUI-64 (8 octets) | the CoJP message (the rest)
 *
 * The EUI-64 is the pseudo EUI-64 of the pledge's Long RD ID
 * (<onrp/id.h>), the name the gateway gives a pledge it serves itself.
 * The router takes it from the MAC peer of the join link, never from
 * what the pledge wrote; it delivers an answer only to its own pledge on
 * a join link, on the CoJP endpoint only (rule J1). TS 103 636-5 has no
 * relay; the format is OpenNR+'s (impl.). Plain C, header only: the
 * gateway host includes it as well.
 */

#ifndef ONRP_CVG_RELAY_H_
#define ONRP_CVG_RELAY_H_

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONRP_RELAY_HDR_LEN 8U

/* [pledge | msg] into out: the octets written, -EMSGSIZE (cap), -EINVAL. */
static inline int onrp_relay_encode(const uint8_t pledge[8], const uint8_t *msg, size_t len,
				    uint8_t *out, size_t cap)
{
	if (pledge == NULL || (msg == NULL && len != 0U) || out == NULL || len == 0U) {
		return -EINVAL;
	}
	if (cap < ONRP_RELAY_HDR_LEN + len) {
		return -EMSGSIZE;
	}
	memcpy(out, pledge, ONRP_RELAY_HDR_LEN);
	memmove(&out[ONRP_RELAY_HDR_LEN], msg, len);
	return (int)(ONRP_RELAY_HDR_LEN + len);
}

/* The pledge and the message (pointing into in); -EBADMSG: no message. */
static inline int onrp_relay_decode(const uint8_t *in, size_t len, uint8_t pledge[8],
				    const uint8_t **msg, size_t *msg_len)
{
	if (in == NULL || len <= ONRP_RELAY_HDR_LEN) {
		return -EBADMSG;
	}
	memcpy(pledge, in, ONRP_RELAY_HDR_LEN);
	*msg = &in[ONRP_RELAY_HDR_LEN];
	*msg_len = len - ONRP_RELAY_HDR_LEN;
	return 0;
}

#ifdef __cplusplus
}
#endif

#endif /* ONRP_CVG_RELAY_H_ */
