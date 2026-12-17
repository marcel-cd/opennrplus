// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Join server internals shared by jrc*.c (not an API). */

#ifndef ONRP_JOIN_JRC_PRIV_H_
#define ONRP_JOIN_JRC_PRIV_H_

#include <onrp/join/jrc.h>

/* A new session for peer (an old one of the same peer is replaced), or
 * NULL when all are busy. */
struct onrp_jrc_session *jrc_take(struct onrp_jrc *j, uint64_t peer, uint32_t now_ms);
/* The live session of peer, or NULL. */
struct onrp_jrc_session *jrc_find(struct onrp_jrc *j, uint64_t peer, uint32_t now_ms);
void jrc_free(struct onrp_jrc_session *s);
void jrc_event(const struct onrp_jrc *j, uint64_t peer, enum onrp_jrc_event ev, int err);

/* The three requests a pledge sends (jrc_msg.c); *out_len 0: no answer. */
int jrc_msg1(struct onrp_jrc *j, uint64_t peer, const struct onrp_coap *req, uint32_t now_ms,
	     uint8_t *out, size_t cap, size_t *out_len);
int jrc_msg3(struct onrp_jrc *j, struct onrp_jrc_session *s, const uint8_t *in, size_t len,
	     uint8_t *out, size_t cap, size_t *out_len);
int jrc_join(struct onrp_jrc *j, struct onrp_jrc_session *s, const uint8_t *in, size_t len,
	     uint8_t *out, size_t cap, size_t *out_len);

#endif /* ONRP_JOIN_JRC_PRIV_H_ */
