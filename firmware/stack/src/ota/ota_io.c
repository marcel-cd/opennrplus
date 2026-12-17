// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity and its store (<onrp/ota_store.h> struct onrp_ota_store;
 * doc/stack/update.org): one read at a time, done at once or later — a
 * gateway's radio fetches from its host, a Zephyr node from its flash on
 * the update's thread (onrp_ota_read_done()) — into the window rb, which
 * holds [ra_off, ra_off + ra_n) of the file (impl.).
 *
 *  - Where the window starts: at the check's next octet, else at the
 *    lowest octet the child served still needs (ota_fill.c); one outside
 *    it starts it anew there (a block asked again). Reads of up to
 *    ONRP_OTA_READ_MAX append as room frees, so the next blocks are there
 *    when the child's transfer TBs are built (no read in the MAC's
 *    context waits for the store).
 *  - The window moves only while no read is with the platform: the read
 *    writes into it. A read for a window started anew counts for nothing.
 *  - A failed read is tried again (a host that did not answer at once);
 *    the check gives up after OTA_READ_TRIES in a row.
 *  - The check: the OTA file header gives the length, the image ID and
 *    the image file's start (4.2); the CRC-16 of the image file must be
 *    that image ID (4.2, TS 103 636-3 6.1.2), the header's ID the file's;
 *    its first octets say whose the file is (ota_pull_head()).
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "ota_priv.h"

#define OTA_READ_TRIES 10U

bool ota_io_has(const struct onrp_ota *o, uint32_t off, uint32_t len)
{
	return off >= o->ra_off && off - o->ra_off + len <= o->ra_n;
}

uint32_t ota_io_avail(const struct onrp_ota *o, uint32_t off)
{
	return off >= o->ra_off && off - o->ra_off < o->ra_n ? o->ra_n - (off - o->ra_off) : 0U;
}

const uint8_t *ota_io_at(const struct onrp_ota *o, uint32_t off)
{
	return &o->rb[off - o->ra_off];
}

/* Empty from off on. */
static void restart(struct onrp_ota *o, uint32_t off)
{
	o->ra_gen++;
	o->ra_off = off;
	o->ra_n = 0;
}

void ota_io_cancel(struct onrp_ota *o)
{
	/* A read with the platform still fills rb: no new one until its
	 * completion comes (rd_wait stays); it counts for nothing then. */
	o->staged = false;
	restart(o, 0);
}

void ota_io_check(struct onrp_ota *o)
{
	o->chk_off = 0;
	o->chk_crc = 0;
	o->pull.head_n = 0;
	o->file.head = false;
	restart(o, 0);
}

/* A piece of the check: headers, then the CRC over the image file. */
static void check_piece(struct onrp_ota *o, const uint8_t *p, uint32_t n)
{
	struct onrp_ota_file *f = &o->file;
	struct onrp_ota_pull *pl = &o->pull;
	struct onrp_ota_file_hdr h;
	uint32_t at = o->chk_off;

	if (pl->head_n < ONRP_OTA_HEAD_LEN) {
		uint32_t k = ONRP_OTA_HEAD_LEN - pl->head_n < n ? ONRP_OTA_HEAD_LEN - pl->head_n : n;

		memcpy(&pl->head[pl->head_n], p, k);
		pl->head_n = (uint16_t)(pl->head_n + k);
	}
	if (at == 0) {
		int hl = onrp_ota_file_hdr_decode(p, n, &h);

		/* 4.2: Length is the image file's; the header's ID its CRC. */
		if (hl < 0 || f->total != (uint32_t)hl + h.length ||
		    (f->hdr_len != 0U && (f->image != h.image || f->hdr_len != hl))) {
			o->chk_off = f->total;
			ota_checked(o, false);
			return;
		}
		f->hdr_len = (uint16_t)hl;
		f->image = h.image;
		f->length = h.length;
	}
	if (at + n > f->hdr_len) {
		uint32_t from = at < f->hdr_len ? f->hdr_len - at : 0U;

		o->chk_crc = onrp_ota_crc16(o->chk_crc, &p[from], n - from);
	}
	o->chk_off += n;
	(void)ota_pull_head(o); /* whose it is */
	if (o->chk_off >= f->total) {
		ota_checked(o, o->chk_crc == f->image);
	}
}

static bool checking(const struct onrp_ota *o)
{
	return o->pull.st == PULL_CHECK && o->chk_off < o->file.total;
}

/* The check takes what the window has (its first piece: the headers). */
static void check_run(struct onrp_ota *o)
{
	uint32_t n = ota_io_avail(o, o->chk_off);
	uint32_t want = o->chk_off == 0U ? ONRP_MIN(o->file.total, (uint32_t)ONRP_OTA_BUF) : 1U;

	if (checking(o) && n >= want) {
		check_piece(o, ota_io_at(o, o->chk_off), n);
	}
}

/* The lowest octet still needed: the check's, the child served's. */
static uint32_t need(const struct onrp_ota *o)
{
	if (checking(o)) {
		return o->chk_off;
	}
	return o->state == ONRP_OTA_DISTRIBUTE ? ota_fill_need(o) : UINT32_MAX;
}

static void place(struct onrp_ota *o)
{
	uint32_t at = need(o);
	uint32_t d;

	if (o->rd_wait || at == UINT32_MAX) {
		return;
	}
	if (at < o->ra_off || at > o->ra_off + o->ra_n) {
		restart(o, at);
		return;
	}
	d = at - o->ra_off;
	if (d != 0U) {
		memmove(o->rb, &o->rb[d], o->ra_n - d);
		o->ra_n = (uint16_t)(o->ra_n - d);
		o->ra_off = at;
	}
}

static void done(struct onrp_ota *o, int result)
{
	if (o->rd_gen != o->ra_gen) {
		return; /* for a window started anew since */
	}
	if (result != (int)o->rd_len) {
		if (++o->rd_err >= OTA_READ_TRIES && checking(o)) {
			o->rd_err = 0;
			ota_event(o, ONRP_OTA_EVT_FAILED, ONRP_OTA_WHY_STORE);
			o->chk_off = o->file.total;
			ota_checked(o, false);
		}
		return; /* again at the next pump */
	}
	o->rd_err = 0;
	o->ra_n = (uint16_t)(o->ra_n + o->rd_len);
}

/* One read into the window's free room, if one is due. */
static bool read_more(struct onrp_ota *o)
{
	uint32_t end = o->ra_off + o->ra_n, len;
	int r;

	if (!o->has_store || o->rd_wait || need(o) == UINT32_MAX || end >= o->file.total) {
		return false;
	}
	len = ONRP_MIN((uint32_t)ONRP_OTA_RA - o->ra_n, o->file.total - end);
	if (len < ONRP_MIN((uint32_t)ONRP_OTA_BUF, o->file.total - end)) {
		return false; /* the window is full enough */
	}
	len = ONRP_MIN(len, (uint32_t)ONRP_OTA_READ_MAX);
	o->rd_off = end;
	o->rd_len = (uint16_t)len;
	o->rd_gen = o->ra_gen;
	o->stats.reads++;
	r = o->store.read(o->store.ctx, end, &o->rb[o->ra_n], len);
	if (r == -EINPROGRESS) {
		o->rd_wait = true; /* onrp_ota_read_done() */
		return false;
	}
	done(o, r);
	return r == (int)len;
}

void ota_io_ahead(struct onrp_ota *o)
{
	/* Bounded: a store that reads at once fills the window here. */
	for (unsigned int i = 0; i < 4U; i++) {
		place(o);
		if (!read_more(o)) {
			return;
		}
	}
}

void ota_io_pump(struct onrp_ota *o)
{
	/* Bounded: a store that reads at once checks a whole file here. */
	for (unsigned int guard = 0; guard < 4096U && o->has_store; guard++) {
		uint32_t at = o->chk_off;

		place(o);
		check_run(o);
		if (o->state == ONRP_OTA_DISTRIBUTE) {
			ota_pass_send(o); /* the pass's First Blocks and blocks */
			ota_fill_send(o); /* the First Block, blocks as messages */
		}
		place(o);
		if (!read_more(o) && at == o->chk_off) {
			return;
		}
	}
}

void onrp_ota_read_done(struct onrp_ota *o, int result, uint64_t now_ms)
{
	o->now_ms = now_ms;
	if (!o->rd_wait) {
		return;
	}
	o->rd_wait = false;
	done(o, result);
	ota_io_pump(o);
}
