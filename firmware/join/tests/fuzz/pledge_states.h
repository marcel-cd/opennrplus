// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The states a joining node is in when fuzz_pledge.c hands it a random
 * input: the node, the join server of its own network, and a false join
 * server with a key pair of its own that answers in its place. Each state
 * is made once, with the true network's key pinned at the node and
 * without, and copied back before every input.
 */

#ifndef PLEDGE_STATES_H_
#define PLEDGE_STATES_H_

#include "world.h"

enum pledge_state {
	PLEDGE_SENT_1, /* message_1 sent, no answer yet */
	PLEDGE_SENT_3, /* message_3 and its Join Request sent, the true answer kept back */
	PLEDGE_ASKED,  /* told "pending", asked again, the true answer kept back */
	PLEDGE_IS_IN,  /* joined */
	PLEDGE_STATES,
};

#define PLEDGE_NAME     7U          /* the node's name on the radio */
#define PLEDGE_TRUE_NET 0x12345678U /* the Network ID in the true network's "ok" */

struct pledge_world {
	struct world_net net;   /* the node's own network: it knows the node */
	struct world_net other; /* the false join server: another key, another Network ID */
	struct world_node node;
	uint8_t eph[ONRP_JOIN_P256_LEN]; /* an ephemeral key for the false join server's own answers */
	uint8_t last[ONRP_COJP_MSG_MAX]; /* what the node sent last */
	size_t last_len;
	uint8_t next[ONRP_COJP_MSG_MAX]; /* the true join server's answer that was kept back */
	size_t next_len;
	uint32_t now_ms;
};

extern struct pledge_world pw;

void pledge_states_build(void);
/* pw is the state again as it was built, and the random numbers start anew. */
void pledge_state_start(enum pledge_state st, bool pinned);
/* The first inputs of fuzz_pledge.c (fuzz_seeds()). */
void pledge_seeds(void);

#endif /* PLEDGE_STATES_H_ */
