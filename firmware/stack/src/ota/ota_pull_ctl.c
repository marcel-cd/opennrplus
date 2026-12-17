// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity, PT: what its parent says and its timers (TS 103
 * 874-4 V2.1.1 5.3, 6.2, 6.5; doc/stack/update.org). The transfer itself:
 * ota_pull.c.
 *
 *  - Software Image Available of its parent for the active process, the
 *    file not here, the action at least 1: Start Transfer after a random
 *    delay (5.3 "should"; OTA_JITTER_MS, impl.).
 *  - Block Transfer Failure (5.3, Table 6.5-2): high load — wait at least
 *    150 s and a random 0..300 s, then Start Transfer again (the transfer
 *    resumes); general error — what it has goes, no Start Transfer to
 *    that FT for 300 s. Heard while it waits too (a Start Transfer sent
 *    again crossed it).
 *  - Timers (impl.): no First Block after OTA_START_MS — Start Transfer
 *    again (its parent may be serving another: it keeps its turn so); a
 *    Block Request without its block after OTA_REQ_MS — asked again while
 *    blocks come, else only the first one (no flood of requests to a
 *    parent that does not answer); nothing at all for OTA_LOST_MS — Start
 *    Transfer again. The store had no room: looked at again after
 *    OTA_ROOM_MS.
 */

#include <errno.h>
#include <string.h>

#include "ota_priv.h"

static void offered(struct onrp_ota *o, uint32_t from, const struct onrp_ota_msg *m)
{
	struct onrp_ota_pull *p = &o->pull;

	if (o->state != ONRP_OTA_RETRIEVE || m->process != o->ctl.process_id ||
	    p->skip == (uint8_t)(m->process + 1U) || p->st == PULL_CHECK || p->st == PULL_DONE ||
	    (p->parent == from && p->st != PULL_NONE)) {
		return; /* not now, not this process, or under way already */
	}
	p->parent = from;
	p->st = PULL_WAIT;
	p->at_ms = o->now_ms + ota_random(o, OTA_JITTER_MS); /* 5.3 */
	if (from == p->ban_ft && p->at_ms < p->ban_ms) {
		p->at_ms = p->ban_ms;
	}
}

void ota_pull_rx(struct onrp_ota *o, uint32_t from, const struct onrp_ota_msg *m)
{
	struct onrp_ota_pull *p = &o->pull;

	if (m->id == ONRP_OTA_MSG_AVAILABLE) {
		offered(o, from, m);
		return;
	}
	if (from != p->parent || !o->has_ctl || m->process != o->ctl.process_id ||
	    (m->id != ONRP_OTA_MSG_FAILURE && m->image != o->ctl.image_id)) {
		return;
	}
	if (m->id == ONRP_OTA_MSG_FIRST && (p->st == PULL_START || p->st == PULL_RUN)) {
		ota_pull_first(o, m);
	} else if (m->id == ONRP_OTA_MSG_BLOCK && p->st == PULL_RUN) {
		ota_pull_block(o, m);
	} else if (m->id == ONRP_OTA_MSG_FAILURE &&
		   (p->st == PULL_START || p->st == PULL_RUN || p->st == PULL_WAIT)) {
		if (m->cause == ONRP_OTA_CAUSE_GENERAL) {
			ota_pull_abort(o, ONRP_OTA_WHY_ABORTED); /* 5.3 */
			return;
		}
		/* Table 6.5-2: at least 150 s plus a random 0..300 s. */
		memset(p->req, 0, sizeof(p->req));
		p->st = PULL_WAIT;
		p->at_ms = o->now_ms + OTA_HIGH_LOAD_MS + ota_random(o, OTA_BACKOFF_MS);
		o->stats.high_load++;
		ota_event(o, ONRP_OTA_EVT_FAILED, ONRP_OTA_WHY_HIGH_LOAD);
	}
}

void ota_pull_completed(struct onrp_ota *o)
{
	struct onrp_ota_pull *p = &o->pull;
	const struct onrp_ota_msg m = {.id = ONRP_OTA_MSG_COMPLETED, .process = o->ctl.process_id};

	if (p->owe_done && p->parent != 0U) {
		p->owe_done = ota_send(o, p->parent, &m) == -ENOBUFS;
	}
}

bool ota_pull_in_pass(const struct onrp_ota *o)
{
	return o->port.parent_win != NULL && o->port.parent_win(o->port.ctx);
}

void ota_pull_poll(struct onrp_ota *o)
{
	struct onrp_ota_pull *p = &o->pull;
	uint64_t now = o->now_ms;

	if (o->state != ONRP_OTA_RETRIEVE || p->parent == 0U) {
		return;
	}
	/* No First Block, nothing for long: Start Transfer again — now. */
	if ((p->st == PULL_START && now - p->last_ms >= OTA_START_MS) ||
	    (p->st == PULL_RUN && now - p->last_ms >= OTA_LOST_MS)) {
		memset(p->req, 0, sizeof(p->req));
		p->st = PULL_WAIT;
		p->at_ms = now;
	}
	if (p->st == PULL_WAIT && now >= p->at_ms) {
		const struct onrp_ota_msg m = {.id = ONRP_OTA_MSG_START, .process = o->ctl.process_id,
					       .image = o->ctl.image_id};

		if (ota_send(o, p->parent, &m) > 0) {
			p->st = PULL_START;
			p->last_ms = now;
			if (p->got == 0U) {
				ota_event(o, ONRP_OTA_EVT_ASKED, ONRP_OTA_WHY_NONE);
			}
		} else {
			p->at_ms = now + OTA_RETRY_MS;
		}
	} else if (p->st == PULL_RUN && ota_pull_in_pass(o)) {
		/* Its parent's window brings the blocks: none asked for now; the
		 * gaps once it ends (ota_pass.c). */
		memset(p->req, 0, sizeof(p->req));
	} else if (p->st == PULL_RUN) {
		bool flowing = now - p->last_ms < 2U * OTA_REQ_MS;
		bool late = false;

		for (unsigned int i = 0; i < ONRP_OTA_IN_FLIGHT; i++) {
			late |= p->req[i].used && now - p->req[i].at_ms >= OTA_REQ_MS;
		}
		for (unsigned int i = 0; late && i < ONRP_OTA_IN_FLIGHT; i++) {
			/* Asked again below: the late ones, or (nothing comes) the
			 * first one only. */
			if (p->req[i].used && (!flowing || now - p->req[i].at_ms >= OTA_REQ_MS)) {
				p->req[i].used = false;
			}
		}
		if (late && !flowing) {
			const struct onrp_ota_msg m = {.id = ONRP_OTA_MSG_REQUEST,
						       .process = o->ctl.process_id,
						       .image = o->ctl.image_id, .offset = p->got};

			if (ota_send(o, p->parent, &m) > 0) {
				p->req[0].used = true;
				p->req[0].off = p->got;
				p->req[0].at_ms = now;
			}
			return;
		}
		ota_pull_requests(o);
	}
}

uint64_t ota_pull_due(const struct onrp_ota *o)
{
	const struct onrp_ota_pull *p = &o->pull;
	uint64_t t = 0;

	if (p->owe_done) {
		return o->now_ms + OTA_RETRY_MS; /* its Completed (ota_pull_completed()) */
	}

	if (o->state != ONRP_OTA_RETRIEVE || p->parent == 0U) {
		return 0;
	}
	switch (p->st) {
	case PULL_WAIT:
		return p->at_ms;
	case PULL_START:
		return p->last_ms + OTA_START_MS;
	case PULL_RUN:
		t = p->last_ms + OTA_LOST_MS;
		for (unsigned int i = 0; i < ONRP_OTA_IN_FLIGHT; i++) {
			if (p->req[i].used && p->req[i].at_ms + OTA_REQ_MS < t) {
				t = p->req[i].at_ms + OTA_REQ_MS;
			}
			if (!p->req[i].used && p->got < o->file.total && o->store.room != NULL &&
			    o->now_ms + OTA_ROOM_MS < t) {
				t = o->now_ms + OTA_ROOM_MS; /* the store's room again */
			}
		}
		return t;
	default:
		return 0;
	}
}
