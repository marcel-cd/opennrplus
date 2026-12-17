// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity, FT: the blocks of the child served (TS 103 874-4
 * V2.1.1 6.4, 6.7; doc/stack/update.org), from the window ahead of it
 * (ota_io.c).
 *
 *  - In its transfer slot's TBs (onrp_ota_fill(), called by the MAC when
 *    it builds the next one, doc/stack/mac.org "The update's airtime"):
 *    each answers a Block Request with as much of the file from its
 *    offset as the TB carries — the FT's block size (6.7 "up to the
 *    maximum CVG layer SDU size"), one complete CVG SDU per TB (impl.: a
 *    lost TB costs one block and no reassembly at the child; the 9 octets
 *    of the header weigh no more than a segment header would).
 *  - As messages through the data service, what one MAC SDU of its link
 *    carries (impl.): the First Block Transfer (6.4) and the blocks of a
 *    child without transfer TBs — no airtime for it, none come for
 *    OTA_SLOT_MS, or they stopped for OTA_FAST_MS.
 *  - A block whose octets are not in the window yet waits for its read.
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "ota_priv.h"

uint32_t ota_fill_need(const struct onrp_ota *o)
{
	const struct onrp_ota_serve *s = &o->serve;
	uint32_t m = UINT32_MAX;

	if (o->pass.on) {
		return ota_pass_need(o); /* no child served while it runs */
	}
	if (!s->used) {
		return UINT32_MAX;
	}
	if (s->first) {
		return 0;
	}
	for (uint8_t i = 0; i < s->n_want; i++) {
		m = ONRP_MIN(m, s->want[i]);
	}
	/* None asked yet: the next in order, read ahead. */
	m = m == UINT32_MAX ? s->hi : m;
	return m < o->file.total ? m : UINT32_MAX;
}

static void drop_want(struct onrp_ota_serve *s, uint8_t i)
{
	memmove(&s->want[i], &s->want[i + 1U], (size_t)(--s->n_want - i) * sizeof(s->want[0]));
}

static void sent(struct onrp_ota *o, uint32_t off, uint32_t len)
{
	struct onrp_ota_serve *s = &o->serve;

	s->sent += len;
	s->hi = ONRP_MAX(s->hi, off + len);
	o->stats.blocks_out++;
}

/* One block as a message: true if it went (or cannot go: dropped). */
static bool send_one(struct onrp_ota *o, uint8_t id, uint32_t off)
{
	struct onrp_ota_serve *s = &o->serve;
	size_t room = o->port.room != NULL ? o->port.room(o->port.ctx, s->child) : 0U;
	uint32_t len;
	int r;

	room = room > ONRP_OTA_BLOCK_HDR ? room - ONRP_OTA_BLOCK_HDR : 0U;
	room = ONRP_MIN(room, (size_t)ONRP_OTA_BUF);
	if (room < OTA_BLOCK_MIN) {
		return false; /* no link to it now */
	}
	len = ONRP_MIN((uint32_t)room, o->file.total - off);
	if (!ota_io_has(o, off, len)) {
		return false; /* its read first */
	}

	const struct onrp_ota_msg m = {
		.id = id,
		.process = o->ctl.process_id,
		.image = o->ctl.image_id,
		.length = o->file.length,
		.offset = off,
		.data = ota_io_at(o, off),
		.data_len = len,
	};

	r = ota_send(o, s->child, &m);
	o->staged = r == -ENOBUFS;
	if (o->staged) {
		return false; /* the data service's buffer first: the next pump */
	}
	if (r > 0) {
		sent(o, off, len);
	}
	return true;
}

void ota_fill_send(struct onrp_ota *o)
{
	struct onrp_ota_serve *s = &o->serve;

	if (!s->used) {
		return;
	}
	if (s->fast && o->now_ms - s->fill_ms >= OTA_FAST_MS) {
		s->fast = false; /* no transfer TBs for it any more: messages */
	}
	/* Its airtime given: its transfer TBs come (told on its own slot, once
	 * the slots in the region moved off it: up to their keep-alive);
	 * messages without them, or none for OTA_SLOT_MS. */
	if (s->fast || (s->airtime && o->now_ms - s->start_ms < OTA_SLOT_MS)) {
		return;
	}
	if (s->first) {
		s->first = !send_one(o, ONRP_OTA_MSG_FIRST, 0);
		return;
	}
	while (s->n_want != 0U && send_one(o, ONRP_OTA_MSG_BLOCK, s->want[0])) {
		drop_want(s, 0);
	}
}

int onrp_ota_fill(struct onrp_ota *o, uint32_t child, uint8_t *msg, size_t cap, uint64_t now_ms)
{
	struct onrp_ota_serve *s = &o->serve;

	o->now_ms = now_ms;
	if (!s->used || s->child != child || o->state != ONRP_OTA_DISTRIBUTE ||
	    cap <= ONRP_OTA_BLOCK_HDR + OTA_BLOCK_MIN) {
		return 0;
	}
	s->fast = true;
	s->fill_ms = now_ms;
	/* The First Block (6.4) first, then the Block Requests in order. */
	for (int i = s->first ? -1 : 0; i < (int)s->n_want; i++) {
		uint32_t off = i < 0 ? 0U : s->want[i];
		uint32_t len = ONRP_MIN((uint32_t)(cap - ONRP_OTA_BLOCK_HDR), o->file.total - off);
		int k;

		if (!ota_io_has(o, off, len)) {
			if (i < 0) {
				break; /* nothing before the First Block */
			}
			continue; /* its read first */
		}

		const struct onrp_ota_msg m = {
			.id = i < 0 ? ONRP_OTA_MSG_FIRST : ONRP_OTA_MSG_BLOCK,
			.process = o->ctl.process_id,
			.image = o->ctl.image_id,
			.length = o->file.length,
			.offset = off,
			.data = ota_io_at(o, off),
			.data_len = len,
		};

		k = onrp_ota_msg_encode(&m, msg, cap); /* 6.4, 6.7 */
		if (k <= 0) {
			return 0;
		}
		if (i < 0) {
			s->first = false;
		} else {
			drop_want(s, (uint8_t)i);
		}
		sent(o, off, len);
		o->stats.msg_out++;
		ota_io_ahead(o); /* the next reads (no message from here) */
		return k;
	}
	ota_io_ahead(o);
	return 0;
}
