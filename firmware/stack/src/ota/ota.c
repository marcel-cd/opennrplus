// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity: control and states (TS 103 874-4 V2.1.1 4.1.2,
 * 5.2, 5.4; rule O1; <onrp/ota.h>, doc/stack/update.org).
 *
 *  - The OTA Control Element (Annex A) comes with the node's CDC. A new
 *    process (another process ID, image ID or length) ends what ran:
 *    no service, the transfer forgotten unless the store holds that
 *    image already.
 *  - States (5.2): idle while the action is 0 ("OTA process is off": no
 *    distribution, no processing) or there is no store; distribute when
 *    the store holds the target file, checked, and an FT runs (Figure
 *    5.2-2); a PT only node with it stays idle (Figure 5.2-3); else
 *    retrieve.
 *  - Taking into use (5.4): the target file complete, its vendor and
 *    model this device's, action 2: at once, once per process (TAKE
 *    event). Action 3, after a delay, is not supported (ota_ctl.c).
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "ota_priv.h"

void onrp_ota_init(struct onrp_ota *o, const struct onrp_ota_cfg *cfg,
		   const struct onrp_ota_port *port)
{
	memset(o, 0, sizeof(*o));
	if (cfg != NULL) {
		o->cfg = *cfg;
	}
	if (port != NULL) {
		o->port = *port;
	}
}

void onrp_ota_store_set(struct onrp_ota *o, const struct onrp_ota_store *s)
{
	ota_io_cancel(o);
	o->has_store = s != NULL && s->read != NULL && s->write != NULL && s->erase != NULL &&
		       s->capacity != NULL;
	if (o->has_store) {
		o->store = *s;
	}
	memset(&o->file, 0, sizeof(o->file));
	ota_pull_drop(o);
	ota_update_state(o);
}

void ota_event(struct onrp_ota *o, uint8_t type, uint8_t why)
{
	struct onrp_ota_evt e = {
		.type = type,
		.why = why,
		.process_id = o->has_ctl ? o->ctl.process_id : o->file.process,
		.image_id = o->file.valid ? o->file.image : o->ctl.image_id,
		.percent = o->pull.pct,
		.for_this_device = o->file.mine,
		.header_read = o->file.head,
		.offset = o->file.complete ? o->file.total : ota_runs_held(&o->pull),
		.total = o->file.total,
	};

	if (o->port.event != NULL) {
		o->port.event(o->port.ctx, &e);
	}
}

uint32_t ota_random(const struct onrp_ota *o, uint32_t below)
{
	return below != 0U && o->port.random != NULL ? o->port.random(o->port.ctx) % below : 0U;
}

int ota_send(struct onrp_ota *o, uint32_t peer, const struct onrp_ota_msg *m)
{
	uint8_t buf[ONRP_OTA_MSG_MAX_HDR + ONRP_OTA_BUF]; /* a block as a message: one MAC SDU */
	int len = onrp_ota_msg_encode(m, buf, sizeof(buf));
	int r;

	if (len < 0 || o->port.send == NULL) {
		return len < 0 ? len : -ENOTSUP;
	}
	r = o->port.send(o->port.ctx, peer, buf, (size_t)len);
	o->stats.msg_out += r > 0;
	return r;
}

bool ota_target(const struct onrp_ota *o)
{
	return o->has_ctl && o->file.valid && o->file.image == o->ctl.image_id &&
	       o->file.length == o->ctl.image_len;
}

static bool can_serve(const struct onrp_ota *o)
{
	return o->port.children != NULL && o->port.children(o->port.ctx, NULL, 0) >= 0;
}

void ota_update_state(struct onrp_ota *o)
{
	uint8_t was = o->state;

	if (!o->has_ctl || o->ctl.action == ONRP_OTA_ACTION_NONE || !o->has_store ||
	    o->pull.skip == (uint8_t)(o->ctl.process_id + 1U)) {
		o->state = ONRP_OTA_IDLE; /* off, or out of this process (not its file) */
	} else if (ota_target(o) && o->file.complete) {
		o->state = can_serve(o) ? ONRP_OTA_DISTRIBUTE : ONRP_OTA_IDLE;
	} else {
		o->state = ONRP_OTA_RETRIEVE;
	}
	if (was == ONRP_OTA_DISTRIBUTE && o->state != ONRP_OTA_DISTRIBUTE) {
		ota_serve_end_all(o);
	}
	if (was != ONRP_OTA_DISTRIBUTE && o->state == ONRP_OTA_DISTRIBUTE) {
		ota_offer_all(o); /* 5.2: start sending Software Image Available */
	}
	if (o->state == ONRP_OTA_IDLE && o->pull.st != PULL_DONE && o->pull.st != PULL_CHECK) {
		ota_pull_stop(o);
	}
}

/* 5.4: the target, here and checked, this device's; action 2. */
static void check_take(struct onrp_ota *o)
{
	if (!o->file.complete || !o->file.mine || !ota_target(o) ||
	    o->taken == (uint8_t)(o->ctl.process_id + 1U)) {
		return;
	}
	if (o->ctl.action == ONRP_OTA_ACTION_USE) {
		o->taken = (uint8_t)(o->ctl.process_id + 1U);
		ota_event(o, ONRP_OTA_EVT_TAKE, ONRP_OTA_WHY_NONE);
	}
}

void ota_checked(struct onrp_ota *o, bool ok)
{
	if (!ok) {
		ota_event(o, ONRP_OTA_EVT_FAILED, ONRP_OTA_WHY_CHECK);
		memset(&o->file, 0, sizeof(o->file));
		ota_pull_drop(o); /* as "general error": no Start to that FT for 300 s */
		o->pull.ban_ft = o->pull.parent;
		o->pull.ban_ms = o->now_ms + OTA_BAN_MS;
		ota_update_state(o);
		return;
	}
	o->file.complete = true;
	o->file.process = o->has_ctl ? o->ctl.process_id : o->file.process;
	o->pull.st = PULL_DONE;
	o->pull.got = o->file.total;
	o->pull.n_run = 0;
	o->pull.pct = 100U;
	ota_event(o, ONRP_OTA_EVT_COMPLETE, ONRP_OTA_WHY_NONE);
	ota_update_state(o);
	check_take(o);
}

void onrp_ota_control(struct onrp_ota *o, const struct onrp_ota_ctl *c, uint64_t now_ms)
{
	o->now_ms = now_ms;
	if (c == NULL) {
		o->has_ctl = false;
		ota_update_state(o);
		return;
	}
	bool fresh = !o->has_ctl || c->process_id != o->ctl.process_id || c->image_id != o->ctl.image_id ||
		     c->image_len != o->ctl.image_len;

	o->ctl = *c;
	o->has_ctl = true;
	if (fresh) {
		o->taken = 0;
		ota_serve_end_all(o);
		o->n_offer = 0;
		if (!ota_target(o)) {
			ota_io_cancel(o);
			ota_pull_drop(o); /* another file: from the start */
			o->pull.ban_ms = 0;
			memset(&o->file, 0, sizeof(o->file));
		} else if (o->file.complete) {
			/* A new process for the file it holds already (the update
			 * was stopped and started again): it says so for this
			 * process — the backend counts the nodes by that word,
			 * and waited for it without end (the bench, 2026-12-14:
			 * two nodes with the file, none shown). */
			o->file.process = c->process_id;
			ota_event(o, ONRP_OTA_EVT_COMPLETE, ONRP_OTA_WHY_NONE);
		}
	}
	ota_update_state(o);
	check_take(o);
	ota_io_pump(o);
}

int onrp_ota_holds(const struct onrp_ota *o, uint32_t total)
{
	if (!o->has_store) {
		return -ENODEV;
	}
	if (total < ONRP_OTA_FILE_HDR_MIN || total > o->store.capacity(o->store.ctx)) {
		return -EFBIG;
	}
	return o->file.valid && o->file.complete && o->file.total == total ? 1 : 0;
}

int onrp_ota_hold(struct onrp_ota *o, uint32_t total, uint64_t now_ms)
{
	o->now_ms = now_ms;
	if (!o->has_store) {
		return -ENODEV;
	}
	if (total < ONRP_OTA_FILE_HDR_MIN || total > o->store.capacity(o->store.ctx)) {
		return -EINVAL;
	}
	ota_io_cancel(o);
	ota_pull_drop(o);
	o->file = (struct onrp_ota_file){.valid = true, .total = total};
	o->pull.st = PULL_CHECK;
	ota_io_check(o); /* the headers and the image ID, then complete */
	ota_io_pump(o);
	return 0;
}

void onrp_ota_rx(struct onrp_ota *o, uint32_t from, bool from_child, const uint8_t *msg,
		 size_t len, uint64_t now_ms)
{
	struct onrp_ota_msg m;

	o->now_ms = now_ms;
	if (onrp_ota_msg_decode(msg, len, &m) != 0) {
		o->stats.bad++;
		return;
	}
	o->stats.msg_in++;
	if (from_child) {
		ota_serve_rx(o, from, &m);
	} else {
		ota_pull_rx(o, from, &m);
	}
	ota_io_pump(o);
}

void onrp_ota_parent(struct onrp_ota *o, uint32_t parent, uint64_t now_ms)
{
	o->now_ms = now_ms;
	if (parent != o->pull.parent && o->pull.parent != 0U) {
		ota_pull_stop(o); /* the new parent offers it again; resumed from there */
		o->pull.parent = 0;
	}
}

void onrp_ota_child(struct onrp_ota *o, uint32_t child, bool came, uint64_t now_ms)
{
	o->now_ms = now_ms;
	if (!came) {
		ota_serve_forget(o, child);
	} else if (o->state == ONRP_OTA_DISTRIBUTE) {
		ota_offer(o, child);
	}
}

void onrp_ota_poll(struct onrp_ota *o, uint64_t now_ms)
{
	o->now_ms = now_ms;
	ota_update_state(o);
	ota_pull_completed(o);
	ota_pull_poll(o);
	ota_serve_poll(o);
	check_take(o);
	ota_io_pump(o);
}

static uint64_t earliest(uint64_t a, uint64_t b)
{
	return a == 0U ? b : (b == 0U || a < b ? a : b);
}

uint64_t onrp_ota_due_ms(const struct onrp_ota *o)
{
	uint64_t t = earliest(ota_pull_due(o), ota_serve_due(o));

	return o->staged ? earliest(t, o->now_ms + OTA_RETRY_MS) : t;
}

/* Octets per second since since_ms (0 before a second went). */
static uint32_t rate(uint32_t octets, uint64_t since_ms, uint64_t now_ms)
{
	uint64_t ms = now_ms > since_ms ? now_ms - since_ms : 0U;

	return ms >= 1000U ? (uint32_t)((uint64_t)octets * 1000U / ms) : 0U;
}

void onrp_ota_status(const struct onrp_ota *o, struct onrp_ota_status *st)
{
	const struct onrp_ota_pull *p = &o->pull;
	const struct onrp_ota_serve *s = &o->serve;
	bool pulling = p->st == PULL_START || p->st == PULL_RUN;

	*st = (struct onrp_ota_status){
		.state = o->state,
		.has_control = o->has_ctl,
		.control = o->ctl,
		.complete = o->file.complete,
		.for_this_device = o->file.mine,
		.header_read = o->file.head,
		.parent = pulling ? p->parent : 0U,
		.offset = o->file.complete ? o->file.total : ota_runs_held(p),
		.total = o->file.total,
		.waiting = p->st == PULL_WAIT && p->at_ms > o->now_ms,
		.started = p->st == PULL_START,
		.rate = s->used ? rate(s->sent, s->start_ms, o->now_ms)
			: p->st == PULL_RUN ? rate(p->got - p->start_got, p->start_ms, o->now_ms)
					    : 0U,
		.serving = s->used,
		.child = s->used ? s->child : 0U,
		.child_offset = s->hi,
		.child_fast = s->fast,
		.stats = o->stats,
	};
	/* The ones waiting their turn, the first ones in order. */
	for (uint8_t i = 0; i < o->n_offer; i++) {
		st->queue_count += o->offer[i].queued;
	}
	for (uint8_t k = 0; k < ONRP_ARRAY_SIZE(st->queue) && k < st->queue_count; k++) {
		const struct onrp_ota_offer *best = NULL;

		for (uint8_t i = 0; i < o->n_offer; i++) {
			const struct onrp_ota_offer *f = &o->offer[i];
			bool listed = false;

			for (uint8_t j = 0; j < k; j++) {
				listed |= st->queue[j] == f->child;
			}
			if (f->queued && !listed && (best == NULL || f->q_ms < best->q_ms)) {
				best = f;
			}
		}
		st->queue[k] = best != NULL ? best->child : 0U;
	}
}
