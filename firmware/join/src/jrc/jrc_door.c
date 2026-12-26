// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The door of the join server (jrc_door.h). */

#include <string.h>

#include <onrp/join/jrc_door.h>

enum what { NOTHING, MESSAGE_1, JOIN, ANSWER };

/* From the CoAP head and the options alone. */
static enum what classify(const uint8_t *msg, size_t len, bool registered)
{
	struct onrp_coap m;

	if (len > ONRP_COJP_MSG_MAX || onrp_coap_decode(&m, msg, len) != 0) {
		return NOTHING;
	}
	if (m.code == ONRP_COAP_POST) {
		if (onrp_coap_find(&m, ONRP_COAP_OPT_OSCORE) != NULL) {
			return JOIN; /* message_3, or a pending node asks again */
		}
		return onrp_cojp_is_edhoc_path(&m) ? MESSAGE_1 : NOTHING;
	}
	/* RFC 7252 3: the classes 2, 4 and 5 are responses */
	return registered && m.code >= ONRP_COAP_CODE(2, 0) ? ANSWER : NOTHING;
}

static bool same(const struct onrp_jrc_door_slot *s, uint64_t via, uint64_t peer)
{
	return s->turn != 0U && s->msg.via == via && s->msg.peer == peer;
}

static unsigned int held(const struct onrp_jrc_door *d, uint64_t via)
{
	unsigned int n = 0;

	for (size_t i = 0; i < ONRP_JRC_DOOR_PLEDGES; i++) {
		n += d->pledge[i].turn != 0U && d->pledge[i].msg.via == via ? 1U : 0U;
	}
	return n;
}

/* A pledge's place: its own one, a free one, or the newest of the path
 * with the most, when that one still has as many as this one after it. */
static struct onrp_jrc_door_slot *pledge_slot(struct onrp_jrc_door *d, uint64_t via, uint64_t peer)
{
	struct onrp_jrc_door_slot *free = NULL, *newest = NULL;
	unsigned int mine = held(d, via), most = mine + 1U;

	for (size_t i = 0; i < ONRP_JRC_DOOR_PLEDGES; i++) {
		struct onrp_jrc_door_slot *s = &d->pledge[i];

		if (same(s, via, peer)) {
			return s;
		}
		if (s->turn == 0U) {
			free = s;
			continue;
		}
		unsigned int n = held(d, s->msg.via);

		if (n > most || (newest != NULL && n == most && s->turn > newest->turn)) {
			most = n;
			newest = s;
		}
	}
	if (mine >= ONRP_JRC_DOOR_PER_VIA) {
		return NULL;
	}
	return free != NULL ? free : newest;
}

static struct onrp_jrc_door_slot *answer_slot(struct onrp_jrc_door *d, uint64_t via, uint64_t peer)
{
	struct onrp_jrc_door_slot *free = NULL;

	for (size_t i = 0; i < ONRP_JRC_DOOR_ANSWERS; i++) {
		if (same(&d->answer[i], via, peer)) {
			return &d->answer[i];
		}
		if (d->answer[i].turn == 0U) {
			free = &d->answer[i];
		}
	}
	return free;
}

/* The index of this pledge's entry, else of the one to use for it: a
 * free one or the oldest. A stranger with many names only makes the
 * table forget: it never keeps anybody out. */
static size_t source(const struct onrp_jrc_door *d, uint64_t via, uint64_t peer, uint32_t now_ms)
{
	size_t at = 0;

	for (size_t i = 0; i < ONRP_JRC_DOOR_SOURCES; i++) {
		if (d->src[i].used && d->src[i].via == via && d->src[i].peer == peer) {
			return i;
		}
		if (d->src[at].used &&
		    (!d->src[i].used || now_ms - d->src[i].ms > now_ms - d->src[at].ms)) {
			at = i;
		}
	}
	return at;
}

static bool too_soon(const struct onrp_jrc_door *d, uint64_t via, uint64_t peer, uint32_t now_ms)
{
	size_t i = source(d, via, peer, now_ms);

	return d->src[i].used && d->src[i].via == via && d->src[i].peer == peer &&
	       now_ms - d->src[i].ms < ONRP_JRC_DOOR_MSG1_MS;
}

enum onrp_jrc_door_say onrp_jrc_door_put(struct onrp_jrc_door *d, uint64_t via, uint64_t peer,
					 bool registered, const uint8_t *msg, size_t len,
					 uint32_t now_ms)
{
	enum what w = classify(msg, len, registered);
	struct onrp_jrc_door_slot *s;

	if (w == NOTHING) {
		return ONRP_JRC_DOOR_NOT_FOR_US;
	}
	if (w == MESSAGE_1 && too_soon(d, via, peer, now_ms)) {
		return ONRP_JRC_DOOR_TOO_SOON;
	}
	s = w == ANSWER ? answer_slot(d, via, peer) : pledge_slot(d, via, peer);
	if (s == NULL) {
		return ONRP_JRC_DOOR_FULL;
	}
	if (w == MESSAGE_1 && same(s, via, peer) && !s->msg1) {
		return ONRP_JRC_DOOR_TOO_SOON; /* its message_3 waits there */
	}
	if (w == MESSAGE_1) { /* only one that got a place counts */
		size_t i = source(d, via, peer, now_ms);

		d->src[i].used = true;
		d->src[i].ms = now_ms;
		d->src[i].via = via;
		d->src[i].peer = peer;
	}
	if (!same(s, via, peer)) { /* a newer message of the same one keeps the turn */
		s->turn = ++d->turn;
	}
	s->msg1 = w == MESSAGE_1;
	s->msg.via = via;
	s->msg.peer = peer;
	s->msg.len = (uint16_t)len;
	memcpy(s->msg.data, msg, len);
	return ONRP_JRC_DOOR_TAKEN;
}

static bool take_first(struct onrp_jrc_door_slot *slots, size_t n, struct onrp_jrc_door_msg *out)
{
	struct onrp_jrc_door_slot *first = NULL;

	for (size_t i = 0; i < n; i++) {
		if (slots[i].turn != 0U && (first == NULL || slots[i].turn < first->turn)) {
			first = &slots[i];
		}
	}
	if (first == NULL) {
		return false;
	}
	*out = first->msg;
	first->turn = 0U;
	return true;
}

bool onrp_jrc_door_get(struct onrp_jrc_door *d, struct onrp_jrc_door_msg *out)
{
	bool any = take_first(d->answer, ONRP_JRC_DOOR_ANSWERS, out) ||
		   take_first(d->pledge, ONRP_JRC_DOOR_PLEDGES, out);

	if (onrp_jrc_door_waiting(d) == 0U) {
		d->turn = 0U; /* starts anew, so it never runs over */
	}
	return any;
}

unsigned int onrp_jrc_door_waiting(const struct onrp_jrc_door *d)
{
	unsigned int n = 0;

	for (size_t i = 0; i < ONRP_JRC_DOOR_PLEDGES; i++) {
		n += d->pledge[i].turn != 0U ? 1U : 0U;
	}
	for (size_t i = 0; i < ONRP_JRC_DOOR_ANSWERS; i++) {
		n += d->answer[i].turn != 0U ? 1U : 0U;
	}
	return n;
}
