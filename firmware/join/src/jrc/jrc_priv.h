// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Join server internals shared by jrc*.c (not an API). */

#ifndef ONRP_JOIN_JRC_PRIV_H_
#define ONRP_JOIN_JRC_PRIV_H_

#include <onrp/join/jrc.h>

/* A pledge as the message at hand names it, and the message's time. */
struct jrc_from {
	uint64_t via, peer;
	uint32_t now_ms;
};

/* The places (jrc_places.c). jrc_wait_take(): the pledge's own newest of
 * two, else a free one, NULL if there is none (jrc_wait_room() says so
 * before the work is done; jrc.h: nobody gives way). jrc_session_take()
 * always finds one: the node's own one of before, else a free one, else
 * the oldest of the path that has the most. Both hand it out empty but
 * for its `at`. */
bool jrc_wait_room(struct onrp_jrc *j, const struct jrc_from *f);
struct onrp_jrc_waiting *jrc_wait_take(struct onrp_jrc *j, const struct jrc_from *f);
struct onrp_jrc_session *jrc_session_take(struct onrp_jrc *j, const struct jrc_from *f,
					  const struct onrp_jrc_node *node);
/* The one whose connection identifier (C_R, the message's OSCORE kid) the
 * pledge names, over whatever path it came; NULL: none, or its time is over. */
struct onrp_jrc_waiting *jrc_wait_find(struct onrp_jrc *j, const struct jrc_from *f, uint8_t c_r);
struct onrp_jrc_session *jrc_session_find(struct onrp_jrc *j, const struct jrc_from *f,
					  uint8_t c_r);
/* A connection identifier no other run or session of this pledge has. */
uint8_t jrc_new_cid(struct onrp_jrc *j, const struct jrc_from *f);
void jrc_wait_free(struct onrp_jrc_waiting *w);
void jrc_session_free(struct onrp_jrc_session *s);
/* A pledge has its proof: its other runs over that path are over. */
void jrc_wait_done(struct onrp_jrc *j, const struct jrc_from *f);
/* A proven node got its last answer: what it had pending is over. */
void jrc_session_done(struct onrp_jrc *j, const struct onrp_jrc_node *node);

void jrc_event(const struct onrp_jrc *j, uint64_t peer, enum onrp_jrc_event ev, int err);

/* The three requests a pledge sends (jrc_msg.c); *out_len 0: no answer. */
int jrc_msg1(struct onrp_jrc *j, const struct jrc_from *f, const struct onrp_coap *req,
	     uint8_t *out, size_t cap, size_t *out_len);
int jrc_msg3(struct onrp_jrc *j, const struct jrc_from *f, struct onrp_jrc_waiting *w,
	     const uint8_t *in, size_t len, uint8_t *out, size_t cap, size_t *out_len);
int jrc_again(struct onrp_jrc *j, const struct jrc_from *f, struct onrp_jrc_session *s,
	      const uint8_t *in, size_t len, uint8_t *out, size_t cap, size_t *out_len);

#endif /* ONRP_JOIN_JRC_PRIV_H_ */
