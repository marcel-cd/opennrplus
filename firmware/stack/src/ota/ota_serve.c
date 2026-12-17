// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity, FT: distributing the file to its children (TS 103
 * 874-4 V2.1.1 5.2, 5.3, 6.2-6.8; doc/stack/update.org).
 *
 *  - Distribute (5.2): Software Image Available to every child by
 *    unicast (5.3), to a child that comes later too; again after
 *    OTA_OFFER_MS to one that did not start, OTA_OFFER_TRIES times, then
 *    every OTA_OFFER_LATE_MS until it completed or stays out (impl.: a
 *    lost one is not repeated by the far end; one that came before the
 *    child knew the update was not taken).
 *  - One child at a time (impl.): it gets the update's airtime from its
 *    Start Transfer on (the port's airtime(): nearly the whole frame,
 *    doc/stack/mac.org) and its blocks (ota_fill.c); one that finds the
 *    file is not its own aborts after the first block and gives it back.
 *  - A Start Transfer (or a Block Request) of another child while one is
 *    served: it waits its turn, in the order they asked — the First Block
 *    Transfer comes when its turn comes (5.3: "has the capability to start
 *    the data transfer process"; impl.). No "FT side high load" for a
 *    parent merely busy (6.5 allows it, does not require it): a child told
 *    so would wait 150 to 450 s, the cell finishes in minutes this way.
 *    One that asks no more for OTA_QUEUE_MS loses its place (it asks
 *    again: Start Transfer every 10 s while it waits).
 *  - The child served until Block Transfer Completed, a failure, or
 *    OTA_IDLE_MS without a message — OTA_DONE_MS once it had every block
 *    (impl.: one that took the file into use and restarted before its
 *    Completed went); then its airtime ends and the next one's turn
 *    begins.
 *  - A start for another process or image, or without the whole file
 *    here: general error (5.3).
 *  - Several waiting: the file once through its window to them all (the
 *    pass, ota_pass.c), then each one's gaps in turn. The child served
 *    alone at that moment joins the pass (impl.: a slow one does not hold
 *    up the others).
 */

#include <errno.h>
#include <string.h>

#include "ota_priv.h"

static bool served(const struct onrp_ota *o, uint32_t child)
{
	return o->serve.used && o->serve.child == child;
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
	/* The children ask within their random delay (5.3): a pass waits for
	 * them, so that it begins with all of them. */
	o->pass.not_before = o->now_ms + OTA_PASS_GATHER_MS;
	uint32_t ids[ONRP_OTA_OFFER_MAX];
	int n = o->port.children != NULL ? o->port.children(o->port.ctx, ids, ONRP_OTA_OFFER_MAX)
					 : 0;

	for (int i = 0; i < n; i++) {
		ota_offer(o, ids[i]);
	}
}

static void close_served(struct onrp_ota *o)
{
	struct onrp_ota_serve *s = &o->serve;

	if (s->used && s->airtime && o->port.airtime != NULL) {
		o->port.airtime(o->port.ctx, s->child, false);
	}
	o->staged = false;
	memset(s, 0, sizeof(*s));
}

/* Serve child from now on (a start: its First Block first). */
static void begin(struct onrp_ota *o, uint32_t child, bool start)
{
	o->serve = (struct onrp_ota_serve){.used = true, .child = child, .first = start,
					   .start_ms = o->now_ms, .last_ms = o->now_ms};
}

/* The next one's turn: the one that asked first. */
static void next(struct onrp_ota *o)
{
	struct onrp_ota_offer *best = NULL;

	if (o->state != ONRP_OTA_DISTRIBUTE || o->pass.on) {
		return; /* the pass runs */
	}
	if (o->serve.used) {
		/* Enough wait for a pass while one is served alone: that one joins
		 * it — it keeps what it has and fetches its gaps after it like the
		 * others (a slow child does not hold up the cell). Its service
		 * ends only once the window is there. */
		uint32_t c = o->serve.child;

		if (ota_pass_start(o, c)) {
			close_served(o);
		} else if (o->pass.want) {
			struct onrp_ota_offer *f = offer_of(o, c, true);

			close_served(o); /* its transfer region for the window */
			if (f != NULL) {
				f->queued = true; /* it waits with the others: in the pass */
				f->q_ms = o->now_ms;
			}
		}
		return;
	}
	if (ota_pass_start(o, 0) || o->pass.want) {
		return; /* the pass, or waiting for its window */
	}
	for (uint8_t i = 0; i < o->n_offer; i++) {
		struct onrp_ota_offer *f = &o->offer[i];

		if (f->queued && !f->done && (best == NULL || f->q_ms < best->q_ms)) {
			best = f;
		}
	}
	if (best != NULL) {
		best->queued = false;
		begin(o, best->child, true); /* its Start Transfer is on record */
		if (o->port.airtime != NULL) {
			/* Its airtime now: told while the one before it gets its end. */
			o->serve.airtime = o->port.airtime(o->port.ctx, best->child, true) == 0;
		}
	}
}

void ota_serve_end_all(struct onrp_ota *o)
{
	ota_pass_end(o);
	close_served(o);
	for (uint8_t i = 0; i < o->n_offer; i++) {
		o->offer[i].queued = false;
	}
}

void ota_serve_forget(struct onrp_ota *o, uint32_t child)
{
	struct onrp_ota_offer *f = offer_of(o, child, false);

	if (served(o, child)) {
		close_served(o);
	}
	if (f != NULL) {
		ota_pass_left(o, f);
		*f = o->offer[--o->n_offer];
	}
	next(o);
}

static int send_failure(struct onrp_ota *o, uint32_t child, uint8_t cause)
{
	const struct onrp_ota_msg m = {.id = ONRP_OTA_MSG_FAILURE, .process = o->ctl.process_id,
				       .image = o->ctl.image_id, .cause = cause};

	return ota_send(o, child, &m);
}

/* Block Transfer Failure to child: now, or — no buffer — at the next poll. */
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

static void want(struct onrp_ota_serve *s, uint32_t off)
{
	for (uint8_t i = 0; i < s->n_want; i++) {
		if (s->want[i] == off) {
			return;
		}
	}
	if (s->n_want < ONRP_OTA_WANT_MAX) {
		s->want[s->n_want++] = off;
	}
}

/* A Start Transfer or a Block Request of the child served. */
static void ask(struct onrp_ota *o, const struct onrp_ota_msg *m)
{
	struct onrp_ota_serve *s = &o->serve;

	s->last_ms = o->now_ms;
	if (m->id == ONRP_OTA_MSG_START) {
		s->first = true;
		s->n_want = 0;
	} else {
		want(s, m->offset);
	}
	if (!s->airtime && o->port.airtime != NULL) {
		/* The update's airtime from its start on (impl.: the slot is
		 * told while the First Block waits for it — one round trip on
		 * its own slot less); none free now: its blocks as messages
		 * meanwhile, asked again at its next message. */
		s->airtime = o->port.airtime(o->port.ctx, s->child, true) == 0;
	}
}

void ota_serve_rx(struct onrp_ota *o, uint32_t from, const struct onrp_ota_msg *m)
{
	struct onrp_ota_offer *f = offer_of(o, from, false);

	switch (m->id) {
	case ONRP_OTA_MSG_COMPLETED:
	case ONRP_OTA_MSG_FAILURE:
		/* 5.3: done, or the process aborted: the transfer stops. Every
		 * child that completed counts once, served alone or in a pass. */
		if (o->has_ctl && m->process == o->ctl.process_id) {
			o->stats.served += m->id == ONRP_OTA_MSG_COMPLETED &&
					   (served(o, from) || (f != NULL && !f->done));
			if (served(o, from)) {
				close_served(o);
			}
		}
		if (f != NULL && (m->id == ONRP_OTA_MSG_COMPLETED || m->cause == ONRP_OTA_CAUSE_GENERAL)) {
			f->done = true; /* it has it, or stays out */
			f->queued = false;
			ota_pass_left(o, f);
		}
		next(o);
		return;
	case ONRP_OTA_MSG_START:
	case ONRP_OTA_MSG_REQUEST:
		break;
	default:
		return;
	}
	if (o->state != ONRP_OTA_DISTRIBUTE || m->process != o->ctl.process_id ||
	    m->image != o->ctl.image_id || (m->id == ONRP_OTA_MSG_REQUEST && m->offset >= o->file.total)) {
		failure(o, from, ONRP_OTA_CAUSE_GENERAL);
		if (served(o, from)) {
			close_served(o);
			next(o);
		}
		return;
	}
	f = offer_of(o, from, true);
	if (f == NULL) {
		failure(o, from, ONRP_OTA_CAUSE_HIGH_LOAD); /* 6.5: no place to wait in */
		o->stats.high_load++;
		return;
	}
	f->seen_ms = o->now_ms;
	f->done = false;
	if (ota_pass_rx(o, f, m)) {
		return; /* in the pass */
	}
	if (!o->serve.used) {
		f->queued = false;
		begin(o, from, m->id == ONRP_OTA_MSG_START); /* a request resumes (impl.) */
	}
	if (served(o, from)) {
		ask(o, m);
	} else if (!f->queued) {
		f->queued = true; /* its turn comes (impl.) */
		f->q_ms = o->now_ms;
		o->stats.queued++;
		next(o); /* enough waiting now: a pass */
	}
}

void ota_serve_poll(struct onrp_ota *o)
{
	uint64_t now = o->now_ms;

	/* Silent: its airtime ends, the next one's turn — sooner when it had
	 * every block (it completed and restarted, its Completed lost). */
	if (o->serve.used && (now - o->serve.last_ms >= OTA_IDLE_MS ||
			      (o->serve.hi >= o->file.total && o->serve.n_want == 0U &&
			       now - o->serve.last_ms >= OTA_DONE_MS))) {
		close_served(o);
	}
	for (uint8_t i = 0; i < o->n_offer; i++) {
		struct onrp_ota_offer *f = &o->offer[i];

		f->queued &= now - f->seen_ms < OTA_QUEUE_MS;
		if (f->fail != 0U && send_failure(o, f->child, (uint8_t)(f->fail - 1U)) == -ENOBUFS) {
			return; /* the next poll */
		}
		f->fail = 0;
	}
	next(o);
	if (o->state != ONRP_OTA_DISTRIBUTE) {
		return;
	}
	for (uint8_t i = 0; i < o->n_offer; i++) {
		struct onrp_ota_offer *f = &o->offer[i];
		const struct onrp_ota_msg m = {.id = ONRP_OTA_MSG_AVAILABLE,
					       .process = o->ctl.process_id};
		int r;

		if (f->done || !f->owed || f->queued || f->pass || now < f->at_ms ||
		    served(o, f->child)) {
			continue;
		}
		r = ota_send(o, f->child, &m); /* 6.2, by unicast (5.3) */
		if (r == -ENOBUFS) {
			return; /* the next poll */
		}
		f->tries++;
		/* OTA_OFFER_TRIES a minute apart, then every OTA_OFFER_LATE_MS
		 * (impl.): a child that took none — it did not know the update
		 * yet, or each was lost — gets the file later, also while a done
		 * update stays in effect. */
		f->at_ms = now + (f->tries < OTA_OFFER_TRIES ? OTA_OFFER_MS : OTA_OFFER_LATE_MS);
	}
}

uint64_t ota_serve_due(const struct onrp_ota *o)
{
	uint64_t t = !o->serve.used ? 0U
		     : o->serve.hi >= o->file.total ? o->serve.last_ms + OTA_DONE_MS
						     : o->serve.last_ms + OTA_IDLE_MS;

	for (uint8_t i = 0; i < o->n_offer; i++) {
		const struct onrp_ota_offer *f = &o->offer[i];
		uint64_t e = f->fail != 0U ? o->now_ms + OTA_RETRY_MS
			     : f->queued   ? f->seen_ms + OTA_QUEUE_MS
			     : o->state == ONRP_OTA_DISTRIBUTE && !f->done && f->owed ? f->at_ms
										       : 0U;

		if (e != 0U && (t == 0U || e < t)) {
			t = e;
		}
	}
	if (ota_pass_due(o) != 0U && (t == 0U || ota_pass_due(o) < t)) {
		t = ota_pass_due(o);
	}
	return t;
}
