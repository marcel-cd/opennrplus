// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The states a join server is in when fuzz_jrc.c hands it a random input:
 * one honest node that the network knows, strangers with key pairs of
 * their own, the join server and its door. Each state is made once and
 * copied back before every input.
 */

#ifndef JRC_STATES_H_
#define JRC_STATES_H_

#include <onrp/join/jrc_door.h>
#include <onrp/join/member.h>

#include "world.h"

enum jrc_state {
	JRC_FRESH,   /* nobody has sent anything */
	JRC_WAITS,   /* the honest node has got message_2 */
	JRC_JOINED,  /* the honest node has joined; an update to it is on its way */
	JRC_PENDING, /* the honest node was told "pending" */
	JRC_FULL,    /* every waiting place is taken by a stranger's message_1 */
	JRC_STATES,
};

#define JRC_NAMES  4U
#define JRC_HONEST 7U /* the honest node's name on the radio; its path is 0 */

/* The names a message can come under: the honest node's and three others. */
extern const uint64_t JRC_NAME[JRC_NAMES];

struct jrc_world {
	struct world_net net;
	struct world_node node;                /* the honest node */
	struct world_node stranger[JRC_NAMES]; /* one per name, each with its own key; the
						* first shows the honest node's EUI-64 */
	struct onrp_jrc_door door;
	uint8_t next[ONRP_COJP_MSG_MAX]; /* JRC_WAITS: the honest node's message_3, not sent yet */
	size_t next_len;
	uint8_t record[ONRP_MEMBER_RECORD_LEN]; /* JRC_JOINED: the member's record as stored */
	struct onrp_oscore_bind update;         /* JRC_JOINED: of the update on its way */
	uint32_t now_ms;
};

extern struct jrc_world w;

void jrc_states_build(void);
/* w is the state again as it was built, and the random numbers start anew. */
void jrc_state_start(enum jrc_state st);
/* The waiting places a name has over a path. */
unsigned int jrc_waiting_of(uint64_t via, uint64_t peer);
/* The first inputs of fuzz_jrc.c (fuzz_seeds()). */
void jrc_seeds(void);

#endif /* JRC_STATES_H_ */
