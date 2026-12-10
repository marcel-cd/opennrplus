// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity, PT: retrieving the file from its parent (TS 103
 * 874-4 V2.1.1 5.2, 5.3, 6.2-6.8; doc/stack/update.org).
 *
 *  - Software Image Available of its parent for the active process, the
 *    file not here, the action at least 1: a random delay (5.3), then
 *    Start Transfer. The First Block Transfer carries the Length: it must
 *    be the control element's (else general error). The transfer covers
 *    the OTA file, header first (impl.: 5.4 checks the Vendor ID after
 *    the transfer, so the header travels): Length + the header's length
 *    octets.
 *  - Block Requests from offset to offset, ONRP_OTA_IN_FLIGHT open at a
 *    time (impl.: the parent always has the next ones, one block in each
 *    of its transfer TBs), a block apart — the largest its parent sent;
 *    one shorter leaves the rest, asked at once. No more than the store
 *    takes now (its room). A block is written where it is new (each octet
 *    once after the erase); one run beyond the received start is kept,
 *    others are asked again.
 *  - All there (5.3: no gap from 0 to the end): Block Transfer Completed,
 *    then the image ID checked (ota_io.c).
 *  - The first block's headers: a node that does not route and finds
 *    another vendor or model aborts (general error) and stays out of
 *    this process; one that routes keeps any file to pass it on.
 *  - Block Transfer Failure (5.3, Table 6.5-2): high load — wait 150 s
 *    and a random 0..300 s, then go on; general error — drop what it
 *    has, no Start Transfer to that FT for 300 s.
 *  - A new parent offers it again; the transfer resumes where it was.
 * The offer, the failures heard and the timers: ota_pull_ctl.c.
 */

#include <errno.h>
#include <string.h>

#include "ota_priv.h"

void ota_pull_drop(struct onrp_ota *o)
{
	struct onrp_ota_pull *p = &o->pull;

	memset(p->req, 0, sizeof(p->req));
	p->st = PULL_NONE;
	p->got = p->ahead = p->ahead_end = 0;
	p->head_n = 0;
	p->pct = 0;
	o->file.valid = o->file.complete ? o->file.valid : false;
}

void ota_pull_stop(struct onrp_ota *o)
{
	struct onrp_ota_pull *p = &o->pull;

	memset(p->req, 0, sizeof(p->req));
	if (p->st == PULL_START || p->st == PULL_RUN || p->st == PULL_WAIT) {
		p->st = PULL_NONE;
	}
}

static void fail(struct onrp_ota *o, uint8_t cause)
{
	const struct onrp_ota_msg m = {.id = ONRP_OTA_MSG_FAILURE, .process = o->ctl.process,
				       .image = o->ctl.image, .cause = cause};

	(void)ota_send(o, o->pull.parent, &m);
}

/* Abort (5.3 general error, from either side): what it has goes, no
 * Start Transfer to that FT for 300 s. */
void ota_pull_abort(struct onrp_ota *o, uint8_t why)
{
	struct onrp_ota_pull *p = &o->pull;

	ota_pull_drop(o);
	o->file.valid = false;
	p->ban_ft = p->parent;
	p->ban_ms = o->now_ms + OTA_BAN_MS;
	p->st = PULL_WAIT;
	p->at_ms = p->ban_ms;
	ota_event(o, ONRP_OTA_EVT_FAILED, why);
}

bool ota_pull_head(struct onrp_ota *o)
{
	struct onrp_ota_pull *p = &o->pull;
	struct onrp_ota_file_hdr h;
	struct onrp_ota_clear_hdr c;
	int n = onrp_ota_file_hdr_decode(p->head, p->head_n, &h);
	bool clear;

	if (o->file.head || (n < 0 && p->head_n < ONRP_OTA_FILE_HDR_UUID)) {
		return false;
	}
	if (n > 0 && p->head_n < (uint32_t)n + ONRP_OTA_CLEAR_LEN && p->head_n < o->file.total) {
		return false; /* more to come */
	}
	o->file.head = true;
	clear = n > 0 && onrp_ota_clear_hdr_decode(&p->head[n], p->head_n - (size_t)n, &c) > 0;
	/* 5.4: the Vendor ID says whether the file is for it; the model in
	 * the header in clear (impl.). A vendor EndPoint in the control
	 * element (A.2 extension) it does not know: not its own either. Nor
	 * the version it runs (impl.): a router keeps it to pass on, a leaf
	 * leaves, neither takes it into use again. */
	bool runs = clear && o->cfg.has_runs && c.major == o->cfg.runs.major &&
		    c.minor == o->cfg.runs.minor && c.revision == o->cfg.runs.revision &&
		    c.build == o->cfg.runs.build;

	o->file.mine = n > 0 && h.vendor_type == ONRP_OTA_VENDOR_UUID &&
		       memcmp(h.vendor, o->cfg.vendor, sizeof(o->cfg.vendor)) == 0 && clear &&
		       c.hw_model == o->cfg.hw_model && !runs &&
		       !(o->ctl.has_ep && o->cfg.ep != 0U && o->ctl.ep != o->cfg.ep);
	return !o->file.mine && !o->cfg.can_route;
}

static int put(struct onrp_ota *o, uint32_t a, uint32_t b, uint32_t off, const uint8_t *data)
{
	return b > a ? o->store.write(o->store.ctx, a, &data[a - off], b - a) : 0;
}

/* A block [off, off + len): its new octets into the store. */
static int accept(struct onrp_ota *o, uint32_t off, const uint8_t *data, size_t len)
{
	struct onrp_ota_pull *p = &o->pull;
	uint32_t end = off + (uint32_t)len;
	int err = 0;

	if (end > o->file.total || len == 0) {
		return 0; /* not of this file: asked again */
	}
	/* The store takes it now, or none of it: asked again (impl.). */
	if (o->store.room != NULL && o->store.room(o->store.ctx) < (uint32_t)len) {
		return -EBUSY;
	}
	if (off <= p->got && end > p->got) {
		/* It reaches the run kept ahead — up to its start too: one run
		 * from 0 then (else got stopped at that start, and the requests,
		 * which skip what it has, never asked for anything again). */
		bool ahead = p->ahead_end > p->ahead && p->ahead <= end;

		err = put(o, p->got, ahead ? p->ahead : end, off, data);
		if (err == 0 && ahead) {
			err = put(o, p->ahead_end, end, off, data);
			/* Beyond the run not taken now (-EBUSY): asked again. */
			p->got = err == 0 && end > p->ahead_end ? end : p->ahead_end;
			p->ahead = p->ahead_end = 0;
		} else if (err == 0) {
			p->got = end;
		}
	} else if (off > p->got && p->ahead_end == p->ahead) {
		err = put(o, off, end, off, data);
		p->ahead = off;
		p->ahead_end = end;
	} else if (off > p->got && off == p->ahead_end) {
		err = put(o, off, end, off, data);
		p->ahead_end = end;
	}
	if (err == 0 && off <= p->head_n && p->head_n < ONRP_OTA_HEAD_LEN && end > p->head_n) {
		size_t k = end - p->head_n;

		k = k < ONRP_OTA_HEAD_LEN - p->head_n ? k : ONRP_OTA_HEAD_LEN - p->head_n;
		memcpy(&p->head[p->head_n], &data[p->head_n - off], k);
		p->head_n = (uint16_t)(p->head_n + k);
	}
	return err;
}

/* What the store takes now; blocks asked for count against it. */
static bool room_for(const struct onrp_ota *o)
{
	const struct onrp_ota_pull *p = &o->pull;
	uint32_t open = 1U;

	if (o->store.room == NULL) {
		return true;
	}
	for (unsigned int k = 0; k < ONRP_OTA_IN_FLIGHT; k++) {
		open += p->req[k].used;
	}
	return o->store.room(o->store.ctx) >= open * p->bs;
}

void ota_pull_requests(struct onrp_ota *o)
{
	struct onrp_ota_pull *p = &o->pull;

	for (unsigned int i = 0; i < ONRP_OTA_IN_FLIGHT; i++) {
		uint32_t off = p->got;
		bool moved = true;

		if (p->req[i].used) {
			continue;
		}
		while (moved) {
			moved = false;
			for (unsigned int k = 0; k < ONRP_OTA_IN_FLIGHT; k++) {
				if (p->req[k].used && off >= p->req[k].off &&
				    off < p->req[k].off + p->bs) {
					off = p->req[k].off + p->bs; /* asked: the block after it */
					moved = true;
				}
			}
			if (p->ahead_end > p->ahead && off >= p->ahead && off < p->ahead_end) {
				off = p->ahead_end;
				moved = true;
			}
		}
		if (off >= o->file.total || !room_for(o)) {
			return;
		}

		const struct onrp_ota_msg m = {.id = ONRP_OTA_MSG_REQUEST, .process = o->ctl.process,
					       .image = o->ctl.image, .offset = off};

		if (ota_send(o, p->parent, &m) <= 0) {
			return; /* no buffer: the next poll */
		}
		p->req[i].used = true;
		p->req[i].off = off;
		p->req[i].at_ms = o->now_ms;
	}
}

/* The headers say whether it stays; progress; all there. */
static void after(struct onrp_ota *o)
{
	struct onrp_ota_pull *p = &o->pull;
	uint8_t pct = (uint8_t)((uint64_t)p->got * 100U / o->file.total);

	if (ota_pull_head(o)) {
		/* Another device's and this node does not route: out. */
		fail(o, ONRP_OTA_CAUSE_GENERAL);
		ota_pull_drop(o);
		o->file.valid = false;
		p->skip = (uint8_t)(o->ctl.process + 1U);
		p->st = PULL_DONE;
		ota_event(o, ONRP_OTA_EVT_SKIPPED, ONRP_OTA_WHY_NONE);
		return;
	}
	if (pct / 10U != p->pct / 10U) {
		p->pct = pct;
		ota_event(o, ONRP_OTA_EVT_PROGRESS, ONRP_OTA_WHY_NONE);
	}
	if (p->got < o->file.total) {
		ota_pull_requests(o);
		return;
	}
	/* 5.3: no gap from offset 0 to the end — said again until the data
	 * service takes it (a node that takes the file into use and restarts
	 * leaves its parent waiting otherwise). */
	p->owe_done = true;
	ota_pull_completed(o);
	memset(p->req, 0, sizeof(p->req));
	p->st = PULL_CHECK;
	ota_io_check(o);
}

void ota_pull_first(struct onrp_ota *o, const struct onrp_ota_msg *m)
{
	struct onrp_ota_pull *p = &o->pull;
	int err;
	int hl = onrp_ota_file_hdr_len(m->data, m->data_len);
	uint32_t total = m->length + (uint32_t)(hl > 0 ? hl : 0);

	if (m->length != o->ctl.length || hl < 0) {
		fail(o, ONRP_OTA_CAUSE_GENERAL);
		ota_pull_abort(o, ONRP_OTA_WHY_LENGTH);
		return;
	}
	if (total > o->store.capacity(o->store.ctx)) {
		fail(o, ONRP_OTA_CAUSE_GENERAL);
		ota_pull_abort(o, ONRP_OTA_WHY_STORE);
		return;
	}
	if (!(o->file.valid && o->file.image == m->image && o->file.total == total)) {
		/* A new file (else: resumed where it was). */
		ota_pull_drop(o);
		p->st = PULL_START;
		if (o->store.erase(o->store.ctx, total) != 0) {
			fail(o, ONRP_OTA_CAUSE_GENERAL);
			ota_pull_abort(o, ONRP_OTA_WHY_STORE);
			return;
		}
		o->file = (struct onrp_ota_file){.valid = true, .process = m->process,
						 .image = m->image, .length = m->length,
						 .total = total, .hdr_len = (uint16_t)hl};
	}
	p->st = PULL_RUN;
	p->bs = (uint16_t)m->data_len;
	p->last_ms = o->now_ms;
	p->start_ms = o->now_ms; /* its rate from here (resumed: from what it had) */
	p->start_got = p->got;
	ota_event(o, ONRP_OTA_EVT_STARTED, ONRP_OTA_WHY_NONE);
	err = accept(o, 0, m->data, m->data_len);
	if (err != 0 && err != -EBUSY) {
		fail(o, ONRP_OTA_CAUSE_GENERAL);
		ota_pull_abort(o, ONRP_OTA_WHY_STORE);
		return;
	}
	o->stats.blocks_in++;
	after(o);
}

void ota_pull_block(struct onrp_ota *o, const struct onrp_ota_msg *m)
{
	struct onrp_ota_pull *p = &o->pull;

	for (unsigned int i = 0; i < ONRP_OTA_IN_FLIGHT; i++) {
		if (p->req[i].used && p->req[i].off == m->offset) {
			p->req[i].used = false;
		}
	}
	p->last_ms = o->now_ms;
	if (m->data_len > p->bs) {
		p->bs = (uint16_t)m->data_len;
	}
	int err = accept(o, m->offset, m->data, m->data_len);

	if (err != 0 && err != -EBUSY) { /* -EBUSY: the store full now, asked again */
		fail(o, ONRP_OTA_CAUSE_GENERAL);
		ota_pull_abort(o, ONRP_OTA_WHY_STORE);
		return;
	}
	o->stats.blocks_in++;
	after(o);
}
