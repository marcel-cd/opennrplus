// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The door of the join server: the messages that wait for it, and which
 * of them get a place. Anybody on the radio can send to the join server,
 * and it works on one message at a time, up to a second for a message_1
 * on a gateway. So each message is looked at when it arrives, without any
 * cryptography (the CoAP head only), and what a stranger can send is
 * bounded before it costs anything:
 *
 *   - a node's answer to a key change (a CoAP response from a registered
 *     node) has places of its own and goes first: no join message can
 *     push it out;
 *   - one message of a pledge waits at a time: a newer one takes its
 *     place, but no message_1 the place of a message_3; and one message_1
 *     per pledge is taken every ONRP_JRC_DOOR_MSG1_MS;
 *   - the pledges behind one path (a router, or the gateway's own radio)
 *     have at most ONRP_JRC_DOOR_PER_VIA places together, so one router's
 *     never take them all. All taken, a path with fewer gets the newest
 *     one of the path that has the most.
 *
 * A pledge is named by the radio (`peer`) and its path (`via`, as in
 * jrc.h). A message without a place is dropped: a pledge sends again
 * after its reply_ms, a key change is sent again too.
 *
 * No OS and no lock: the caller's threads take turns (its mutex).
 */

#ifndef ONRP_JOIN_JRC_DOOR_H_
#define ONRP_JOIN_JRC_DOOR_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/join/cojp.h>

#define ONRP_JRC_DOOR_PLEDGES 6U    /* places for the messages of a join */
#define ONRP_JRC_DOOR_PER_VIA 2U    /* of them, for one path */
#define ONRP_JRC_DOOR_ANSWERS 8U    /* places for the nodes' answers */
#define ONRP_JRC_DOOR_MSG1_MS 5000U /* between two message_1 of one pledge */
#define ONRP_JRC_DOOR_SOURCES 16U   /* pledges whose last message_1 is remembered */

struct onrp_jrc_door_msg {
	uint64_t via, peer;
	uint16_t len;
	uint8_t data[ONRP_COJP_MSG_MAX];
};

/* What the door says to a message; each but TAKEN means: dropped. */
enum onrp_jrc_door_say {
	ONRP_JRC_DOOR_TAKEN,
	ONRP_JRC_DOOR_NOT_FOR_US, /* no message of a join, no answer of a node */
	ONRP_JRC_DOOR_TOO_SOON,   /* a message_1 right after this pledge's one before */
	ONRP_JRC_DOOR_FULL,
};

struct onrp_jrc_door_slot {
	uint32_t turn; /* 0: free; else the smaller one came first */
	bool msg1;
	struct onrp_jrc_door_msg msg;
};

/* About 4 KB, most of it the messages. All zero: empty. */
struct onrp_jrc_door {
	uint32_t turn;
	struct {
		bool used;
		uint32_t ms;
		uint64_t via, peer;
	} src[ONRP_JRC_DOOR_SOURCES];
	struct onrp_jrc_door_slot pledge[ONRP_JRC_DOOR_PLEDGES];
	struct onrp_jrc_door_slot answer[ONRP_JRC_DOOR_ANSWERS];
};

/* A message on the CoJP endpoint. registered: the caller knows `peer` as
 * a node of its network (only the EUI-64 is compared, not proved: the
 * node's OSCORE context does that later). */
enum onrp_jrc_door_say onrp_jrc_door_put(struct onrp_jrc_door *d, uint64_t via, uint64_t peer,
					 bool registered, const uint8_t *msg, size_t len,
					 uint32_t now_ms);

/* The next message, taken out: the nodes' answers first, then what came
 * first. false: none. */
bool onrp_jrc_door_get(struct onrp_jrc_door *d, struct onrp_jrc_door_msg *out);

/* Messages waiting. */
unsigned int onrp_jrc_door_waiting(const struct onrp_jrc_door *d);

#endif /* ONRP_JOIN_JRC_DOOR_H_ */
