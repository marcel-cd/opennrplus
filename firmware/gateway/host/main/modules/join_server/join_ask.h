// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_ask — when the join server asks the cloud for a member's join
 * record (JoinNode CHANGE_NEED), and when a member that does
 * not answer its updates gives up its place among the ones in flight:
 *   - a member it has no record of sends a message: asked at once, then
 *     at most once per node in JOIN_ASK_EVERY_S;
 *   - a member it has a record of leaves JOIN_ASK_UNANSWERED updates in a
 *     row unanswered: it gets no further update until it is heard again
 *     (it is away or off, and must not keep the others waiting);
 *   - heard and unanswered — a message after the first of those updates,
 *     or the one that brings it back — its record may have moved on at
 *     another gateway: the cloud is asked at the next update without an
 *     answer, under the same limit. Not heard: nothing.
 * It remembers JOIN_ASK_NODES nodes, as many as the registry holds. A
 * node that waits to be heard keeps its place there; when the others
 * were all asked about within the limit, a further node waits (a count
 * of unanswered updates may be given up for it). The cloud's "none" is
 * noted, so it is said once per node.
 *
 * Plain logic: the caller brings the time, the lock and whether it may
 * ask now (a broker session, room in the registry); host/test/t_ask.c.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define JOIN_ASK_NODES      128U
#define JOIN_ASK_EVERY_S    600U
#define JOIN_ASK_UNANSWERED 5U

typedef struct {
	uint8_t eui64[8];
	uint32_t asked_s; /* when the cloud was asked last */
	uint8_t tries;    /* updates unanswered in a row */
	uint8_t flags;
} join_ask_node_t;

typedef struct {
	join_ask_node_t n[JOIN_ASK_NODES];
} join_ask_t;

typedef enum {
	JOIN_ASK_UNKNOWN, /* nothing noted of this node */
	JOIN_ASK_QUIET,   /* noted; nothing to ask now */
	JOIN_ASK_NOW,     /* no record here, or one that does not work: ask the cloud */
} join_ask_heard_t;

typedef enum {
	JOIN_ASK_GO_ON,       /* its updates go on */
	JOIN_ASK_GO_ON_ASK,   /* the same, but it was heard meanwhile: ask the cloud */
	JOIN_ASK_GAVE_UP,     /* no further update until it is heard again */
	JOIN_ASK_GAVE_UP_ASK, /* the same, and it was heard meanwhile: ask the cloud */
} join_ask_unanswered_t;

/* A message from the node arrived. *back: it had given up its place and
 * gets updates again. */
join_ask_heard_t join_ask_heard(join_ask_t *a, const uint8_t eui64[8], uint32_t now_s,
				bool may_ask, bool *back);
/* The join server has no record of this member. true: ask the cloud. */
bool join_ask_no_record(join_ask_t *a, const uint8_t eui64[8], uint32_t now_s, bool may_ask);
/* An update to it stayed unanswered. */
join_ask_unanswered_t join_ask_unanswered(join_ask_t *a, const uint8_t eui64[8],
					  uint32_t now_s, bool may_ask);
/* It gave up its place: no update for it until it is heard. */
bool join_ask_waits(const join_ask_t *a, const uint8_t eui64[8]);
/* The updates it left unanswered in a row. */
uint8_t join_ask_tries(const join_ask_t *a, const uint8_t eui64[8]);
/* The cloud has no record of it. true: the first time (say so). */
bool join_ask_none(join_ask_t *a, const uint8_t eui64[8], uint32_t now_s);
/* The cloud said it has none, and gave none since. */
bool join_ask_said_none(const join_ask_t *a, const uint8_t eui64[8]);
/* The cloud gave its record: it has one now, it gets updates again, the
 * count starts again; when the cloud was asked stays noted (not again
 * within the limit, should that record not work either). */
void join_ask_given(join_ask_t *a, const uint8_t eui64[8]);
/* Its record works (the node joined here or answered an update), or the
 * node is gone: nothing noted any more. */
void join_ask_done(join_ask_t *a, const uint8_t eui64[8]);
