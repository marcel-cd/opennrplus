// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity, FT: distributing the file to its children (TS 103
 * 874-4 V2.1.1 5.2, 5.3, 6.2-6.8; doc/stack/update.org).
 *
 *  - Distribute (5.2): Software Image Available to every child by
 *    unicast (5.3), to a child that comes later too; again after
 *    OTA_OFFER_MS to one that did not start, OTA_OFFER_TRIES times at
 *    most (impl.: a lost one is not repeated by the far end).
 *  - Start Transfer of a child: served if one of ONRP_OTA_SERVE_MAX
 *    places is free (impl.), else Block Transfer Failure "FT side high
 *    load detected" (6.5) — it comes back later. A served child gets its
 *    First Block Transfer, each Block Request its Block Transfer, and from
 *    its first Block Request on the update's airtime policy (the port's
 *    airtime(): doc/stack/mac.org; impl.: not before — a child that finds
 *    the file is not its own aborts after the first block). When the MAC
 *    has no block free for it while others transfer with theirs, the child
 *    is paused the same way (6.5: "during the software image transfer";
 *    impl.: one on its own slot alone would hold the others' buffers);
 *    when none has one, it goes on, on its own slot. A request of a child
 *    not served is taken as its start.
 *  - The block size is the FT's (6.7 "up to the maximum CVG SDU"): what
 *    one MAC SDU of that child's link carries, so neither a request nor
 *    its answer is segmented (impl.).
 *  - A child is served until Block Transfer Completed, a failure, or
 *    OTA_IDLE_MS without a message (impl.); then its airtime ends.
 *  - A start for another process or image, or without the whole file
 *    here: general error (5.3).
 */

#include <errno.h>
#include <string.h>

#include "ota_priv.h"

static struct onrp_ota_serve *find(struct onrp_ota *o, uint32_t child)
{
	for (unsigned int i = 0; i < ONRP_OTA_SERVE_MAX; i++) {
		if (o->serve[i].used && o->serve[i].child == child) {
			return &o->serve[i];
		}
	}
	return NULL;
}

static struct onrp_ota_offer *offer_of(struct onrp_ota *o, uint32_t child, bool make)
{
	for (uint8_t i = 0; i < o->n_offer; i++) {
		if (o->offer[i].child == child) {
			return &o->offer[i];
		}
	}
	if (!make || o->n_offer >= ONRP_OTA_OFFER_MAX) {
		return NULL;
	}
	o->offer[o->n_offer] = (struct onrp_ota_offer){.child = child};
	return &o->offer[o->n_offer++];
}

void ota_offer(struct onrp_ota *o, uint32_t child)
{
	struct onrp_ota_offer *f = offer_of(o, child, true);

	if (f != NULL && !f->done) {
		f->owed = true;
		f->tries = 0;
		f->at_ms = o->now_ms;
	}
}

void ota_offer_all(struct onrp_ota *o)
{
	uint32_t ids[ONRP_OTA_OFFER_MAX];
	int n = o->port.children != NULL ? o->port.children(o->port.ctx, ids, ONRP_OTA_OFFER_MAX)
					 : 0;

	for (int i = 0; i < n; i++) {
		ota_offer(o, ids[i]);
	}
}

static void close_slot(struct onrp_ota *o, struct onrp_ota_serve *s)
{
	if (s->airtime && o->port.airtime != NULL) {
		o->port.airtime(o->port.ctx, s->child, false);
	}
	if (o->rd == RD_SERVE && o->rd_child == s->child) {
		ota_io_cancel(o);
	}
	memset(s, 0, sizeof(*s));
}

void ota_serve_end_all(struct onrp_ota *o)
{
	for (unsigned int i = 0; i < ONRP_OTA_SERVE_MAX; i++) {
		if (o->serve[i].used) {
			close_slot(o, &o->serve[i]);
		}
	}
}

void ota_serve_forget(struct onrp_ota *o, uint32_t child)
{
	struct onrp_ota_serve *s = find(o, child);
	struct onrp_ota_offer *f = offer_of(o, child, false);

	if (s != NULL) {
		close_slot(o, s);
	}
	if (f != NULL) {
		*f = o->offer[--o->n_offer];
	}
}

static int send_failure(struct onrp_ota *o, uint32_t child, uint8_t cause)
{
	const struct onrp_ota_msg m = {.id = ONRP_OTA_MSG_FAILURE, .process = o->ctl.process,
				       .image = o->ctl.image, .cause = cause};

	return ota_send(o, child, &m);
}

/* Block Transfer Failure to child: now, or — no buffer — at the next poll
 * (a "high load" that got lost would bring the child back too soon). */
static void failure(struct onrp_ota *o, uint32_t child, uint8_t cause)
{
	struct onrp_ota_offer *f;

	if (send_failure(o, child, cause) != -ENOBUFS) {
		return;
	}
	f = offer_of(o, child, true);
	if (f != NULL) {
		f->fail = (uint8_t)(cause + 1U);
	}
}

static struct onrp_ota_serve *take(struct onrp_ota *o, uint32_t child)
{
	for (unsigned int i = 0; i < ONRP_OTA_SERVE_MAX; i++) {
		struct onrp_ota_serve *s = &o->serve[i];

		if (!s->used) {
			*s = (struct onrp_ota_serve){.used = true, .child = child};
			return s;
		}
	}
	return NULL;
}

/* Another served child transfers with the update's airtime. */
static bool airtime_others(const struct onrp_ota *o, const struct onrp_ota_serve *self)
{
	for (unsigned int i = 0; i < ONRP_OTA_SERVE_MAX; i++) {
		if (&o->serve[i] != self && o->serve[i].used && o->serve[i].airtime) {
			return true;
		}
	}
	return false;
}

static void want(struct onrp_ota_serve *s, uint32_t off)
{
	for (uint8_t i = 0; i < s->n_want; i++) {
		if (s->want[i] == off) {
			return;
		}
	}
	if (s->n_want < ONRP_OTA_IN_FLIGHT + 1U) {
		s->want[s->n_want++] = off;
	}
}

void ota_serve_rx(struct onrp_ota *o, uint32_t from, const struct onrp_ota_msg *m)
{
	struct onrp_ota_serve *s = find(o, from);
	struct onrp_ota_offer *f;

	switch (m->id) {
	case ONRP_OTA_MSG_COMPLETED:
	case ONRP_OTA_MSG_FAILURE:
		/* 5.3: done, or the process aborted: the transfer stops. */
		if (s != NULL && o->has_ctl && m->process == o->ctl.process) {
			o->stats.served += m->id == ONRP_OTA_MSG_COMPLETED;
			close_slot(o, s);
		}
		f = offer_of(o, from, false);
		if (f != NULL && (m->id == ONRP_OTA_MSG_COMPLETED || m->cause == ONRP_OTA_CAUSE_GENERAL)) {
			f->done = true; /* it has it, or stays out */
		}
		return;
	case ONRP_OTA_MSG_START:
	case ONRP_OTA_MSG_REQUEST:
		break;
	default:
		return;
	}
	if (o->state != ONRP_OTA_DISTRIBUTE || m->process != o->ctl.process ||
	    m->image != o->ctl.image || (m->id == ONRP_OTA_MSG_REQUEST && m->offset >= o->file.total)) {
		failure(o, from, ONRP_OTA_CAUSE_GENERAL);
		if (s != NULL) {
			close_slot(o, s);
		}
		return;
	}
	if (s == NULL) {
		s = take(o, from);
	}
	if (s == NULL) {
		failure(o, from, ONRP_OTA_CAUSE_HIGH_LOAD); /* 6.5, Table 6.5-2 */
		o->stats.high_load++;
		return;
	}
	s->last_ms = o->now_ms;
	if (m->id == ONRP_OTA_MSG_START) {
		s->first = true;
		s->n_want = 0;
	} else {
		want(s, m->offset);
		if (!s->airtime && o->port.airtime != NULL) {
			/* The update's airtime; none free while others have it: paused. */
			s->airtime = o->port.airtime(o->port.ctx, from, true) == 0;
			if (!s->airtime && airtime_others(o, s)) {
				failure(o, from, ONRP_OTA_CAUSE_HIGH_LOAD);
				o->stats.high_load++;
				close_slot(o, s);
			}
		}
	}
}

bool ota_serve_next(struct onrp_ota *o, uint32_t *child, uint8_t *id, uint32_t *off,
		    uint16_t *len)
{
	for (unsigned int k = 0; k < ONRP_OTA_SERVE_MAX; k++) {
		/* Round robin: the children take turns with the store. */
		struct onrp_ota_serve *s = &o->serve[(o->stats.blocks_out + k) % ONRP_OTA_SERVE_MAX];
		size_t room;
		uint32_t at;

		if (!s->used || (!s->first && s->n_want == 0)) {
			continue;
		}
		room = o->port.room != NULL ? o->port.room(o->port.ctx, s->child) : 0U;
		room = room > ONRP_OTA_BLOCK_HDR ? room - ONRP_OTA_BLOCK_HDR : 0U;
		room = room < ONRP_OTA_BUF ? room : ONRP_OTA_BUF;
		if (room < OTA_BLOCK_MIN) {
			continue; /* no link to it now */
		}
		if (s->first) {
			s->first = false;
			at = 0;
			*id = ONRP_OTA_MSG_FIRST;
		} else {
			at = s->want[0];
			memmove(&s->want[0], &s->want[1], --s->n_want * sizeof(s->want[0]));
			*id = ONRP_OTA_MSG_BLOCK;
		}
		*child = s->child;
		*off = at;
		*len = (uint16_t)(o->file.total - at < room ? o->file.total - at : room);
		return true;
	}
	return false;
}

void ota_serve_poll(struct onrp_ota *o)
{
	uint64_t now = o->now_ms;

	for (unsigned int i = 0; i < ONRP_OTA_SERVE_MAX; i++) {
		if (o->serve[i].used && now - o->serve[i].last_ms >= OTA_IDLE_MS) {
			close_slot(o, &o->serve[i]); /* silent: its airtime ends */
		}
	}
	for (uint8_t i = 0; i < o->n_offer; i++) {
		struct onrp_ota_offer *f = &o->offer[i];

		if (f->fail != 0U && send_failure(o, f->child, (uint8_t)(f->fail - 1U)) == -ENOBUFS) {
			return; /* the next poll */
		}
		f->fail = 0;
	}
	if (o->state != ONRP_OTA_DISTRIBUTE) {
		return;
	}
	for (uint8_t i = 0; i < o->n_offer; i++) {
		struct onrp_ota_offer *f = &o->offer[i];
		const struct onrp_ota_msg m = {.id = ONRP_OTA_MSG_AVAILABLE,
					       .process = o->ctl.process};
		int r;

		if (f->done || !f->owed || now < f->at_ms || find(o, f->child) != NULL) {
			continue;
		}
		r = ota_send(o, f->child, &m); /* 6.2, by unicast (5.3) */
		if (r == -ENOBUFS) {
			return; /* the next poll */
		}
		f->tries++;
		f->owed = f->tries < OTA_OFFER_TRIES;
		f->at_ms = now + OTA_OFFER_MS;
	}
}

uint64_t ota_serve_due(const struct onrp_ota *o)
{
	uint64_t t = 0;

	for (uint8_t i = 0; i < o->n_offer; i++) {
		if (o->offer[i].fail != 0U) {
			t = o->now_ms + OTA_RETRY_MS; /* a failure owed */
		}
	}
	for (unsigned int i = 0; i < ONRP_OTA_SERVE_MAX; i++) {
		uint64_t e = o->serve[i].last_ms + OTA_IDLE_MS;

		if (o->serve[i].used && (t == 0U || e < t)) {
			t = e;
		}
	}
	for (uint8_t i = 0; o->state == ONRP_OTA_DISTRIBUTE && i < o->n_offer; i++) {
		const struct onrp_ota_offer *f = &o->offer[i];

		if (!f->done && f->owed && (t == 0U || f->at_ms < t)) {
			t = f->at_ms;
		}
	}
	return t;
}
