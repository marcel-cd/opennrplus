// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity and its store (<onrp/ota.h> struct onrp_ota_store;
 * doc/stack/update.org): one read at a time, done at once or later — a
 * gateway's radio fetches a block from its host (onrp_ota_read_done()).
 *
 *  - The check: the whole file read back in pieces of ONRP_OTA_BUF; the
 *    OTA file header gives its length, image ID and the image file's
 *    start (4.2); the CRC-16 of the image file must be that image ID
 *    (4.2, TS 103 636-3 6.1.2), and the header's ID the file's. Its first
 *    octets say whose the file is (ota_pull_head()).
 *  - Serving: the next block a child is owed (ota_serve.c) read into
 *    rbuf and sent as First Block / Block Transfer; one the data service
 *    has no buffer for stays staged and goes at the next pump.
 *  - The check before serving: a router serves only a checked file.
 */

#include <errno.h>
#include <string.h>

#include "ota_priv.h"

void ota_io_cancel(struct onrp_ota *o)
{
	/* A read with the platform still fills rbuf: no new one until its
	 * completion comes (rd_wait stays). */
	o->rd = RD_NONE;
	o->staged = false;
}

void ota_io_check(struct onrp_ota *o)
{
	o->chk_off = 0;
	o->chk_crc = 0;
	o->pull.head_n = 0;
	o->file.head = false;
}

/* A piece of the check: headers, then the CRC over the image file. */
static void check_piece(struct onrp_ota *o, uint32_t n)
{
	struct onrp_ota_file *f = &o->file;
	struct onrp_ota_pull *p = &o->pull;
	struct onrp_ota_file_hdr h;
	uint32_t at = o->chk_off;

	if (p->head_n < ONRP_OTA_HEAD_LEN) {
		uint32_t k = ONRP_OTA_HEAD_LEN - p->head_n < n ? ONRP_OTA_HEAD_LEN - p->head_n : n;

		memcpy(&p->head[p->head_n], o->rbuf, k);
		p->head_n = (uint16_t)(p->head_n + k);
	}
	if (at == 0) {
		int hl = onrp_ota_file_hdr_decode(o->rbuf, n, &h);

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

		o->chk_crc = onrp_ota_crc16(o->chk_crc, &o->rbuf[from], n - from);
	}
	o->chk_off += n;
	(void)ota_pull_head(o); /* whose it is */
	if (o->chk_off >= f->total) {
		ota_checked(o, o->chk_crc == f->image);
	}
}

static bool send_staged(struct onrp_ota *o)
{
	const struct onrp_ota_msg m = {
		.id = o->rd_id,
		.process = o->ctl.process,
		.image = o->ctl.image,
		.length = o->file.length,
		.offset = o->rd_off,
		.data = o->rbuf,
		.data_len = o->rd_len,
	};
	int r = ota_send(o, o->rd_child, &m);

	if (r == -ENOBUFS) {
		return false; /* staged: the next pump */
	}
	o->stats.blocks_out += r > 0;
	o->staged = false;
	o->rd = RD_NONE;
	return true;
}

static void done(struct onrp_ota *o, int result)
{
	if (o->rd == RD_CHECK) {
		o->rd = RD_NONE;
		if (result <= 0) {
			ota_event(o, ONRP_OTA_EVT_FAILED, ONRP_OTA_WHY_STORE);
			o->chk_off = o->file.total;
			ota_checked(o, false);
			return;
		}
		check_piece(o, (uint32_t)result);
		return;
	}
	if (o->rd == RD_SERVE) {
		if (result != (int)o->rd_len) {
			o->rd = RD_NONE; /* not read: the child asks again */
			return;
		}
		o->staged = true;
		(void)send_staged(o);
	}
}

static void start(struct onrp_ota *o, uint8_t kind, uint32_t off, uint16_t len)
{
	int r;

	o->rd = kind;
	o->rd_off = off;
	o->rd_len = len;
	r = o->store.read(o->store.ctx, off, o->rbuf, len);
	if (r == -EINPROGRESS) {
		o->rd_wait = true; /* onrp_ota_read_done() */
		return;
	}
	done(o, r);
}

void ota_io_pump(struct onrp_ota *o)
{
	/* Bounded: a store that reads at once checks a whole file here. */
	for (unsigned int guard = 0; guard < 4096U && o->has_store && !o->rd_wait; guard++) {
		uint32_t child, off;
		uint16_t len;
		uint8_t id;

		if (o->rd == RD_SERVE && o->staged) {
			if (!send_staged(o)) {
				return;
			}
			continue;
		}
		if (o->rd != RD_NONE) {
			return;
		}
		if (o->pull.st == PULL_CHECK && o->chk_off < o->file.total) {
			uint32_t left = o->file.total - o->chk_off;

			start(o, RD_CHECK, o->chk_off,
			      (uint16_t)(left < ONRP_OTA_BUF ? left : ONRP_OTA_BUF));
		} else if (o->state == ONRP_OTA_DISTRIBUTE &&
			   ota_serve_next(o, &child, &id, &off, &len)) {
			o->rd_child = child;
			o->rd_id = id;
			start(o, RD_SERVE, off, len);
		} else {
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
	if (o->rd != RD_NONE) {
		done(o, result);
	}
	ota_io_pump(o);
}
