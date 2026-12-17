// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity, FT: the pass — the file once through its broadcast
 * window to several children at once (impl.; doc/stack/update.org,
 * "Several children at once"). TS 103 874-4 knows the exchange with one
 * child (5.3); the pass sends the same Block Transfer messages (6.7) to
 * all of them, and each child fetches what it missed as before.
 *
 *  - Begun (ota_serve.c, the next turn) when the children waiting for their
 *    turn that were in no pass of this process yet, the one served alone
 *    counted with them, get more through the window together than one at
 *    a time through the transfer slot (OTA_PASS_WORTH) — not before the
 *    children's random delay after the offers went (5.3, OTA_PASS_GATHER_MS:
 *    it begins with all that ask then; one served alone meanwhile joins
 *    it) — the window opens for
 *    them (the port's pass_open(): the MAC tells each by unicast). Where
 *    it does not fit beside the transfer region of the child served, that
 *    child's service ends and the window is tried at each poll for up to
 *    OTA_PASS_RETRY_MS — nobody is served alone meanwhile — then one at a
 *    time again.
 *  - Once every child knows the window, or OTA_PASS_TELL_MS passed: the
 *    file goes into the window in order from offset 0, each message as
 *    long as the window takes (its lowest link), to its children only
 *    (the port's pass_send(): hop limit 1) — first the First Block
 *    Transfer (6.4: the answer to their Start Transfer, the Length), then
 *    Block Transfers (6.7).
 *  - A child that asks while it runs (Start Transfer, a Block Request of
 *    a transfer begun before) is added: the window told it, its First
 *    Block by unicast when the window's went already (a start: also to a
 *    child in it that missed it and asks again) — from the octets of the
 *    window's First Block, kept for that (the read ahead stays with the
 *    blocks: two places in turn would undo each other's reads) — the
 *    blocks from then on.
 *    A Block Request of a child in it waits for the end: the child asks
 *    again then.
 *  - After the last block has gone out (the window's queue empty), or
 *    when every child in it completed or left: the window closes, each
 *    child told; the children ask for their gaps and are served one at a
 *    time (ota_serve.c). One whose window went (no block left) ends it
 *    early: the same.
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "ota_priv.h"

static int members(const struct onrp_ota *o, uint32_t *ids)
{
	int n = 0;

	for (uint8_t i = 0; i < o->n_offer; i++) {
		if (o->offer[i].pass) {
			ids[n++] = o->offer[i].child;
		}
	}
	return n;
}

/* The window for the children in it now (again: the new list). */
static int reopen(struct onrp_ota *o)
{
	uint32_t ids[ONRP_OTA_OFFER_MAX];
	int n = members(o, ids);

	return n > 0 ? o->port.pass_open(o->port.ctx, ids, n) : -ENOENT;
}

/* The pass carries more than one at a time (OTA_PASS_WORTH): the weakest
 * link sets the window's size for all. */
static bool worth(const struct onrp_ota *o, const uint32_t *ids, int n)
{
	size_t room[ONRP_OTA_OFFER_MAX];
	size_t weakest = SIZE_MAX;
	uint32_t sum = 0;

	if (o->port.room == NULL) {
		return false;
	}
	for (int i = 0; i < n; i++) {
		room[i] = o->port.room(o->port.ctx, ids[i]);
		if (room[i] == 0U) {
			return false; /* no link to one now: not the moment */
		}
		weakest = ONRP_MIN(weakest, room[i]);
	}
	for (int i = 0; i < n; i++) {
		sum += (uint32_t)(weakest * 1000U / room[i]);
	}
	return sum > OTA_PASS_WORTH;
}

/* In the pass that begins: waiting its turn, or the child served alone. */
static bool joins(const struct onrp_ota_offer *f, uint32_t also)
{
	return !f->done && !f->passed && (f->queued || (also != 0U && f->child == also));
}

bool ota_pass_start(struct onrp_ota *o, uint32_t also)
{
	uint32_t ids[ONRP_OTA_OFFER_MAX];
	int n = 0;

	if (o->pass.on || o->state != ONRP_OTA_DISTRIBUTE || o->port.pass_open == NULL ||
	    o->port.pass_send == NULL || o->port.pass_room == NULL ||
	    o->now_ms < o->pass.not_before || (!o->pass.want && o->now_ms < o->pass.retry_ms)) {
		return false;
	}
	for (uint8_t i = 0; i < o->n_offer; i++) {
		if (joins(&o->offer[i], also)) {
			ids[n++] = o->offer[i].child;
		}
	}
	if (n < (int)OTA_PASS_MIN || !worth(o, ids, n)) {
		o->pass.want = false;
		return false;
	}
	if (o->port.pass_open(o->port.ctx, ids, n) != 0) {
		if (also != 0U && !o->pass.want) {
			/* The child served alone holds the transfer region, where the
			 * window would go (a frame of the defaults has room for one
			 * of the two): its service ends (the caller), the window is
			 * tried at each poll until it fits. */
			o->pass.want = true;
			o->pass.want_until = o->now_ms + OTA_PASS_RETRY_MS;
		} else if (!o->pass.want || o->now_ms >= o->pass.want_until) {
			/* No room for a window: one at a time; not tried again at
			 * every message. */
			o->pass.want = false;
			o->pass.retry_ms = o->now_ms + OTA_PASS_RETRY_MS;
		}
		return false;
	}
	o->pass.want = false;
	for (uint8_t i = 0; i < o->n_offer; i++) {
		struct onrp_ota_offer *f = &o->offer[i];

		if (joins(f, also)) {
			f->queued = false;
			f->pass = f->passed = true;
			f->first = false; /* the window's first message is its First Block */
		}
	}
	o->pass.on = true;
	o->pass.streaming = false;
	o->pass.off = 0;
	o->pass.start_ms = o->now_ms;
	o->pass.blocks = 0;
	o->pass.head_len = 0;
	o->stats.passes++;
	return true;
}

void ota_pass_end(struct onrp_ota *o)
{
	if (!o->pass.on) {
		return;
	}
	o->pass.on = false;
	for (uint8_t i = 0; i < o->n_offer; i++) {
		o->offer[i].pass = o->offer[i].first = false; /* they ask for their gaps */
	}
	o->port.pass_close(o->port.ctx);
}

void ota_pass_left(struct onrp_ota *o, struct onrp_ota_offer *f)
{
	if (!o->pass.on || !f->pass) {
		return;
	}
	f->pass = f->first = false;
	if (reopen(o) != 0) {
		ota_pass_end(o); /* nobody left in it */
	}
}

bool ota_pass_rx(struct onrp_ota *o, struct onrp_ota_offer *f, const struct onrp_ota_msg *m)
{
	if (!o->pass.on) {
		return false;
	}
	f->queued = false;
	/* A start once the window's First Block went: its own by unicast. */
	bool first = m->id == ONRP_OTA_MSG_START && o->pass.off != 0U;

	if (f->pass) {
		f->first |= first; /* it missed the window's */
		return true;       /* a Block Request: asked again after the pass */
	}
	f->pass = f->passed = true;
	f->first = first;
	if (reopen(o) != 0) {
		f->pass = f->first = false;
		return false; /* served as before */
	}
	return true;
}

/* Child f's First Block Transfer by unicast: true when it went (or cannot:
 * no link to it), false to try again (its read, a buffer). */
static bool first_block(struct onrp_ota *o, const struct onrp_ota_offer *f)
{
	size_t room = o->port.room != NULL ? o->port.room(o->port.ctx, f->child) : 0U;
	uint32_t len;

	room = room > ONRP_OTA_FIRST_HDR ? room - ONRP_OTA_FIRST_HDR : 0U;
	if (room < OTA_BLOCK_MIN) {
		return true; /* no link to it now: it asks again (Start Transfer) */
	}
	if (o->pass.head_len == 0U) {
		return false; /* the window's First Block first */
	}
	len = ONRP_MIN((uint32_t)room, o->pass.head_len);

	const struct onrp_ota_msg m = {
		.id = ONRP_OTA_MSG_FIRST,
		.process = o->ctl.process_id,
		.image = o->ctl.image_id,
		.length = o->file.length,
		.data = o->pass.head,
		.data_len = len,
	};
	int r = ota_send(o, f->child, &m);

	return r != -ENOBUFS;
}

/* The next block into the window: 1 sent, 0 not now, < 0 the window is gone. */
static int block(struct onrp_ota *o, size_t room)
{
	uint8_t buf[ONRP_OTA_MSG_MAX_HDR + ONRP_OTA_BUF];
	uint32_t len;
	int k, r;

	room = room > ONRP_OTA_BLOCK_HDR ? room - ONRP_OTA_BLOCK_HDR : 0U;
	room = ONRP_MIN(room, (size_t)ONRP_OTA_BUF);
	if (room < OTA_BLOCK_MIN) {
		return -EMSGSIZE;
	}
	len = ONRP_MIN((uint32_t)room, o->file.total - o->pass.off);
	if (!ota_io_has(o, o->pass.off, len)) {
		return 0; /* its read first */
	}

	/* 6.4 at offset 0 (the Length), 6.7 after it. */
	const struct onrp_ota_msg m = {
		.id = o->pass.off == 0U ? ONRP_OTA_MSG_FIRST : ONRP_OTA_MSG_BLOCK,
		.process = o->ctl.process_id,
		.image = o->ctl.image_id,
		.length = o->file.length,
		.offset = o->pass.off,
		.data = ota_io_at(o, o->pass.off),
		.data_len = len,
	};

	k = onrp_ota_msg_encode(&m, buf, sizeof(buf));
	if (k <= 0) {
		return -EINVAL;
	}
	r = o->port.pass_send(o->port.ctx, buf, (size_t)k);
	if (r == -ENOBUFS) {
		return 0; /* its queue full: at the next poll */
	}
	if (r < 0) {
		return r;
	}
	if (o->pass.off == 0U) {
		/* Its start, for a child that missed it: a First Block of that
		 * length (any block length goes, 6.4; the rest it fetches). */
		o->pass.head_len = (uint16_t)ONRP_MIN(len, (uint32_t)sizeof(o->pass.head));
		memcpy(o->pass.head, m.data, o->pass.head_len);
	}
	o->pass.off += len;
	o->pass.blocks++;
	o->stats.pass_out++;
	o->stats.blocks_out++;
	return 1;
}

void ota_pass_send(struct onrp_ota *o)
{
	uint8_t told = 0, total = 0, queued = 0;
	size_t room;
	int r = 1;

	if (!o->pass.on || o->state != ONRP_OTA_DISTRIBUTE) {
		return;
	}
	room = o->port.pass_room(o->port.ctx, &told, &total, &queued);
	if (room == 0U) {
		ota_pass_end(o); /* its window went: the children ask for what they miss */
		return;
	}
	if (!o->pass.streaming) {
		if (told < total && o->now_ms - o->pass.start_ms < OTA_PASS_TELL_MS) {
			return;
		}
		o->pass.streaming = true;
	}
	for (uint8_t i = 0; i < o->n_offer; i++) {
		struct onrp_ota_offer *f = &o->offer[i];

		if (f->pass && f->first) {
			if (!first_block(o, f)) {
				break; /* its read or a buffer first: the blocks go on meanwhile */
			}
			f->first = false;
		}
	}
	while (r == 1 && o->pass.off < o->file.total) {
		r = block(o, room);
	}
	if (r < 0) {
		ota_pass_end(o);
		return;
	}
	if (o->pass.off >= o->file.total) {
		/* Ends once the last block went out (what waits would be dropped). */
		(void)o->port.pass_room(o->port.ctx, &told, &total, &queued);
		if (queued == 0U) {
			ota_pass_end(o);
		}
	}
}

uint32_t ota_pass_need(const struct onrp_ota *o)
{
	if (!o->pass.on) {
		return UINT32_MAX;
	}
	return o->pass.off < o->file.total ? o->pass.off : UINT32_MAX;
}

uint64_t ota_pass_due(const struct onrp_ota *o)
{
	if (o->pass.want) {
		return o->now_ms + OTA_RETRY_MS; /* the window tried again */
	}
	if (!o->pass.on) {
		return o->now_ms < o->pass.not_before ? o->pass.not_before : 0U; /* gathered */
	}
	/* Its window's sends wake it too; the waits here in any case. */
	return o->pass.streaming ? o->now_ms + OTA_RETRY_MS : o->pass.start_ms + OTA_PASS_TELL_MS;
}
