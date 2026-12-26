// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* join_ask — see join_ask.h. */

#include "join_ask.h"

#include <string.h>

#define F_USED      0x01U
#define F_NO_RECORD 0x02U /* the join server has none: ask whenever it is heard */
#define F_ASKED     0x04U /* asked_s holds */
#define F_HEARD     0x08U /* a message since the first unanswered update */
#define F_NONE      0x10U /* the cloud has none: said */
#define F_WAITS     0x20U /* gave up its place: no update until it is heard */

static const join_ask_node_t *find_in(const join_ask_t *a, const uint8_t eui64[8])
{
	for (unsigned int i = 0; i < JOIN_ASK_NODES; i++) {
		if ((a->n[i].flags & F_USED) != 0U && memcmp(a->n[i].eui64, eui64, 8) == 0) {
			return &a->n[i];
		}
	}
	return NULL;
}

static join_ask_node_t *find(join_ask_t *a, const uint8_t eui64[8])
{
	return (join_ask_node_t *)find_in(a, eui64);
}

/* Asked within the limit: not again yet. */
static bool asked_lately(const join_ask_node_t *n, uint32_t now_s)
{
	return (n->flags & F_ASKED) != 0U && now_s - n->asked_s < JOIN_ASK_EVERY_S;
}

/* The node's entry; a new one in a free place, else in place of a node
 * that neither waits to be heard nor was asked about within the limit.
 * NULL: no room. */
static join_ask_node_t *entry(join_ask_t *a, const uint8_t eui64[8], uint32_t now_s)
{
	join_ask_node_t *n = find(a, eui64), *old = NULL;

	for (unsigned int i = 0; n == NULL && i < JOIN_ASK_NODES; i++) {
		if ((a->n[i].flags & F_USED) == 0U) {
			n = &a->n[i];
		} else if (old == NULL && (a->n[i].flags & F_WAITS) == 0U &&
			   !asked_lately(&a->n[i], now_s)) {
			old = &a->n[i];
		}
	}
	n = n != NULL ? n : old;
	if (n != NULL && ((n->flags & F_USED) == 0U || memcmp(n->eui64, eui64, 8) != 0)) {
		memset(n, 0, sizeof(*n));
		memcpy(n->eui64, eui64, 8);
		n->flags = F_USED;
	}
	return n;
}

static bool ask(join_ask_node_t *n, uint32_t now_s, bool may_ask)
{
	if (!may_ask || asked_lately(n, now_s)) {
		return false;
	}
	n->asked_s = now_s;
	n->flags |= F_ASKED;
	return true;
}

join_ask_heard_t join_ask_heard(join_ask_t *a, const uint8_t eui64[8], uint32_t now_s,
				bool may_ask, bool *back)
{
	join_ask_node_t *n = find(a, eui64);

	*back = n != NULL && (n->flags & F_WAITS) != 0U;
	if (n == NULL) {
		return JOIN_ASK_UNKNOWN;
	}
	if (*back) {
		/* Heard, and its updates were not answered: it gets them again,
		 * and its record may have moved on. */
		n->tries = 0;
		n->flags &= (uint8_t)~(F_WAITS | F_HEARD);
		return ask(n, now_s, may_ask) ? JOIN_ASK_NOW : JOIN_ASK_QUIET;
	}
	if (n->tries > 0U) {
		n->flags |= F_HEARD;
	}
	return (n->flags & F_NO_RECORD) != 0U && ask(n, now_s, may_ask) ? JOIN_ASK_NOW
									: JOIN_ASK_QUIET;
}

bool join_ask_no_record(join_ask_t *a, const uint8_t eui64[8], uint32_t now_s, bool may_ask)
{
	join_ask_node_t *n = entry(a, eui64, now_s);

	if (n == NULL) {
		return false;
	}
	n->flags |= F_NO_RECORD;
	return ask(n, now_s, may_ask);
}

join_ask_unanswered_t join_ask_unanswered(join_ask_t *a, const uint8_t eui64[8],
					  uint32_t now_s, bool may_ask)
{
	join_ask_node_t *n = entry(a, eui64, now_s);

	if (n == NULL || (n->flags & F_WAITS) != 0U) {
		return JOIN_ASK_GO_ON;
	}
	if (n->tries < UINT8_MAX) {
		n->tries++;
	}
	if (n->tries < JOIN_ASK_UNANSWERED) {
		return (n->flags & F_HEARD) != 0U && ask(n, now_s, may_ask) ? JOIN_ASK_GO_ON_ASK
									     : JOIN_ASK_GO_ON;
	}
	n->flags |= F_WAITS;
	if ((n->flags & F_HEARD) == 0U || !ask(n, now_s, may_ask)) {
		return JOIN_ASK_GAVE_UP; /* away or off; or asked not long ago */
	}
	n->flags &= (uint8_t)~F_HEARD;
	return JOIN_ASK_GAVE_UP_ASK;
}

bool join_ask_waits(const join_ask_t *a, const uint8_t eui64[8])
{
	const join_ask_node_t *n = find_in(a, eui64);

	return n != NULL && (n->flags & F_WAITS) != 0U;
}

uint8_t join_ask_tries(const join_ask_t *a, const uint8_t eui64[8])
{
	const join_ask_node_t *n = find_in(a, eui64);

	return n != NULL ? n->tries : 0U;
}

bool join_ask_none(join_ask_t *a, const uint8_t eui64[8], uint32_t now_s)
{
	join_ask_node_t *n = entry(a, eui64, now_s);
	bool first = n == NULL || (n->flags & F_NONE) == 0U;

	if (n != NULL) {
		n->flags |= F_NONE;
	}
	return first;
}

bool join_ask_said_none(const join_ask_t *a, const uint8_t eui64[8])
{
	const join_ask_node_t *n = find_in(a, eui64);

	return n != NULL && (n->flags & F_NONE) != 0U;
}

void join_ask_given(join_ask_t *a, const uint8_t eui64[8])
{
	join_ask_node_t *n = find(a, eui64);

	if (n != NULL) {
		n->tries = 0;
		n->flags &= F_USED | F_ASKED;
	}
}

void join_ask_done(join_ask_t *a, const uint8_t eui64[8])
{
	join_ask_node_t *n = find(a, eui64);

	if (n != NULL) {
		memset(n, 0, sizeof(*n));
	}
}
