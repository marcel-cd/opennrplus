// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CDD: the entity of a node (TS 103 636-5 V2.2.1 Annex C; rules C1, O1;
 * <onrp/cdd.h>, doc/stack/cdd.org).
 *
 *  - No beacon carries the CDC's number (rule C1; C.2.1.1 is not
 *    followed in this): an FT tells it each child by unicast, in the
 *    Route Info IE of its answers.
 *  - PT (C.2.1.2): that number against its CDC: none stored, another
 *    number or another sink — a Configuration Data Request to that
 *    parent (C.2.2.1). Again after ONRP_CDD_RETRY_MS while no content
 *    came (impl.: a lost request is only repeated by the DLC). Number 0:
 *    not told yet, or the parent holds none (impl.): nothing to ask.
 *  - Content (C.2.3.3) is taken from the parent only (impl.: it flows
 *    down from the sink; a child holds the same or an older one): stored,
 *    each item that is new, changed or gone signalled to its management
 *    entity, the FT tells its children the number, and every child is
 *    owed it unasked (C.2.3.1; the one it came from is the parent, not a child).
 *  - A request (C.2.2.2) of type "complete" is answered with the CDC
 *    (C.2.3.2), any other type ignored; without a CDC nothing is sent.
 *  - What is owed goes when the data service has a buffer (onrp_cdd_poll()).
 */

#include <errno.h>
#include <string.h>

#include <onrp/cdd.h>
#include <onrp/cvg/ep.h>

#define FAIL_RETRY_MS 1000U /* a request the data service did not take (impl.) */

void onrp_cdd_init(struct onrp_cdd *d, uint32_t self, bool sink, const struct onrp_cdd_port *port)
{
	memset(d, 0, sizeof(*d));
	d->self = self;
	d->sink = sink;
	if (port != NULL) {
		d->port = *port;
	}
}

static void announce(struct onrp_cdd *d)
{
	if (d->port.announce != NULL) {
		d->port.announce(d->port.ctx, d->cdc.valid ? d->cdc.seq : ONRP_CDD_SEQ_NONE);
	}
}

static void owe(struct onrp_cdd *d, uint32_t child)
{
	for (uint8_t i = 0; i < d->n_owed; i++) {
		if (d->owed[i] == child) {
			return;
		}
	}
	if (d->n_owed < ONRP_CDD_PUSH_MAX) {
		d->owed[d->n_owed++] = child;
	}
}

static void unowe(struct onrp_cdd *d, uint8_t i)
{
	d->owed[i] = d->owed[--d->n_owed];
}

/* C.2.3.1: unasked to every associated child. */
static void owe_all(struct onrp_cdd *d)
{
	uint32_t ids[ONRP_CDD_PUSH_MAX];
	int n = d->port.children != NULL ? d->port.children(d->port.ctx, ids, ONRP_CDD_PUSH_MAX)
					 : 0;

	for (int i = 0; i < n; i++) {
		owe(d, ids[i]);
		d->stats.pushed++;
	}
}

/* The content on its way to child as handle (struct onrp_cdd). */
static void on_way(struct onrp_cdd *d, uint32_t child, int handle)
{
	uint8_t i = 0;

	while (i < d->n_sent && d->sent[i].child != child) {
		i++;
	}
	if (i == d->n_sent && d->n_sent < ONRP_CDD_PUSH_MAX) {
		d->n_sent++;
	}
	if (i < d->n_sent) {
		d->sent[i].child = child;
		d->sent[i].handle = handle;
	}
}

static void off_way(struct onrp_cdd *d, uint8_t i)
{
	d->sent[i] = d->sent[--d->n_sent];
}

/* The parent announces a CDC other than ours (C.2.1.2). */
static bool differs(const struct onrp_cdd *d)
{
	return d->parent != 0U && d->seen_seq != ONRP_CDD_SEQ_NONE &&
	       (!d->cdc.valid || d->cdc.seq != d->seen_seq || d->cdc.sink != d->seen_sink);
}

static void ask(struct onrp_cdd *d, uint64_t now_ms)
{
	uint8_t pdu[1];
	int len = onrp_cdd_req_encode(ONRP_CDD_REQ_COMPLETE, pdu, sizeof(pdu));
	int r = d->port.send != NULL
			? d->port.send(d->port.ctx, d->parent, ONRP_CVG_EP_CDD_REQ, pdu, (size_t)len)
			: -ENOTSUP;

	d->asking = true;
	if (r > 0) {
		d->stats.req_out++;
		d->asked_ms = now_ms;
	} else {
		/* Not taken: again in a second, not after the full retry. */
		d->asked_ms = now_ms + FAIL_RETRY_MS - ONRP_CDD_RETRY_MS;
	}
}

void onrp_cdd_parent(struct onrp_cdd *d, uint32_t parent, uint32_t sink, uint8_t seq,
		     uint64_t now_ms)
{
	if (d->sink) {
		return;
	}
	if (parent != d->parent) {
		d->asking = false; /* a new parent: ask it at once */
	}
	d->parent = parent;
	d->seen_sink = sink;
	d->seen_seq = seq;
	if (!differs(d)) {
		d->asking = false;
		return;
	}
	if (!d->asking || now_ms - d->asked_ms >= ONRP_CDD_RETRY_MS) {
		ask(d, now_ms);
	}
}

/* C.2.3.3: the content of the parent stored; what changed signalled. */
static void take(struct onrp_cdd *d, const struct onrp_cdc *nc)
{
	uint16_t eps[2U * ONRP_CDD_ITEMS_MAX];
	unsigned int k = 0;
	size_t len;

	d->asking = false;
	if (d->cdc.valid && nc->seq == d->cdc.seq && nc->sink == d->cdc.sink) {
		return; /* the one we hold */
	}
	for (uint8_t i = 0; i < nc->n; i++) {
		if (!d->cdc.valid || !onrp_cdc_item_same(&d->cdc, nc, nc->item[i].ep)) {
			eps[k++] = nc->item[i].ep;
		}
	}
	for (uint8_t i = 0; d->cdc.valid && i < d->cdc.n; i++) {
		if (onrp_cdc_item_get(nc, d->cdc.item[i].ep, &len) == NULL) {
			eps[k++] = d->cdc.item[i].ep; /* gone */
		}
	}
	d->cdc = *nc;
	d->stats.updates++;
	announce(d);
	owe_all(d);
	for (unsigned int i = 0; i < k && d->port.item != NULL; i++) {
		const uint8_t *p = onrp_cdc_item_get(&d->cdc, eps[i], &len);

		d->port.item(d->port.ctx, eps[i], p, len);
	}
}

void onrp_cdd_rx(struct onrp_cdd *d, uint32_t from, uint16_t ep, const uint8_t *pdu, size_t len,
		 uint64_t now_ms)
{
	struct onrp_cdc nc;
	uint8_t type;

	if (ep == ONRP_CVG_EP_CDD_REQ) {
		if (onrp_cdd_req_decode(pdu, len, &type) != 0) {
			d->stats.bad++;
			return;
		}
		d->stats.req_in++;
		if (type == ONRP_CDD_REQ_COMPLETE && d->cdc.valid) {
			owe(d, from); /* C.2.2.2: the complete content */
			onrp_cdd_poll(d, now_ms);
		}
		return;
	}
	if (ep != ONRP_CVG_EP_CDD_RESP) {
		return;
	}
	if (onrp_cdd_content_decode(pdu, len, &nc) != 0) {
		d->stats.bad++;
		return;
	}
	d->stats.content_in++;
	if (d->sink || from != d->parent) {
		return; /* the sink is the source; content flows down only (impl.) */
	}
	take(d, &nc);
}

void onrp_cdd_child_gone(struct onrp_cdd *d, uint32_t child)
{
	for (uint8_t i = 0; i < d->n_sent; i++) {
		if (d->sent[i].child == child) {
			off_way(d, i);
			break;
		}
	}
	for (uint8_t i = 0; i < d->n_owed; i++) {
		if (d->owed[i] == child) {
			unowe(d, i);
			return;
		}
	}
}

void onrp_cdd_sent(struct onrp_cdd *d, int handle, bool delivered)
{
	for (uint8_t i = 0; i < d->n_sent; i++) {
		if (d->sent[i].handle == handle) {
			if (!delivered) {
				owe(d, d->sent[i].child); /* again (impl.) */
			}
			off_way(d, i);
			return;
		}
	}
}

void onrp_cdd_child_came(struct onrp_cdd *d, uint32_t child)
{
	if (d->cdc.valid) {
		owe(d, child);
	}
}

void onrp_cdd_ft_started(struct onrp_cdd *d)
{
	announce(d);
}

void onrp_cdd_poll(struct onrp_cdd *d, uint64_t now_ms)
{
	uint8_t pdu[ONRP_CDD_PDU_MAX];
	int len;

	if (differs(d) && (!d->asking || now_ms - d->asked_ms >= ONRP_CDD_RETRY_MS)) {
		ask(d, now_ms);
	}
	/* On its way and gone without a report (its lifetime over, the link
	 * reset): again (impl.). Looked at every few seconds. */
	if (d->n_sent != 0U && now_ms >= d->check_ms && d->port.pending != NULL) {
		for (uint8_t i = 0; i < d->n_sent;) {
			if (d->port.pending(d->port.ctx, d->sent[i].handle)) {
				i++;
				continue;
			}
			owe(d, d->sent[i].child);
			off_way(d, i);
		}
		d->check_ms = now_ms + 5000U;
	}
	if (d->n_owed == 0 || !d->cdc.valid || d->port.send == NULL) {
		d->n_owed = d->cdc.valid ? d->n_owed : 0U;
		return;
	}
	/* C.2.3.1: always the latest content. */
	len = onrp_cdd_content_encode(&d->cdc, pdu, sizeof(pdu));
	for (uint8_t i = 0; len > 0 && i < d->n_owed;) {
		int r = d->port.send(d->port.ctx, d->owed[i], ONRP_CVG_EP_CDD_RESP, pdu, (size_t)len);

		if (r == -ENOBUFS) {
			return; /* the next poll */
		}
		if (r == -EAGAIN || r == -EBUSY) {
			/* No way to it now (its link not up yet), or older
			 * content still on its way to it: owed still — it gets
			 * the latest after that (C.2.3.1). */
			i++;
			continue;
		}
		d->stats.content_out += r > 0;
		if (r > 0) {
			on_way(d, d->owed[i], r);
		}
		unowe(d, i); /* sent, or that child cannot be reached for good */
	}
}

uint64_t onrp_cdd_due_ms(const struct onrp_cdd *d, uint64_t now_ms)
{
	uint64_t t = differs(d) ? d->asked_ms + ONRP_CDD_RETRY_MS : 0U;

	if (d->n_owed != 0) {
		return now_ms + 200U; /* waiting for a buffer (impl.) */
	}
	if (d->n_sent != 0U && d->port.pending != NULL) {
		uint64_t a = d->check_ms > now_ms ? d->check_ms : now_ms;

		t = t == 0U || a < t ? a : t;
	}
	return t;
}

int onrp_cdd_set(struct onrp_cdd *d, uint16_t ep, const uint8_t *data, size_t len)
{
	int err;

	if (!d->sink) {
		return -EPERM;
	}
	err = onrp_cdc_item_set(&d->cdc, ep, data, len);
	if (err) {
		return err;
	}
	d->cdc.valid = true;
	d->cdc.sink = d->self;
	d->cdc.seq = (uint8_t)(d->cdc.seq % 255U + 1U); /* 1..255: 0 says none */
	d->stats.updates++;
	announce(d);
	owe_all(d);
	if (d->port.item != NULL) {
		const uint8_t *p = onrp_cdc_item_get(&d->cdc, ep, &len);

		d->port.item(d->port.ctx, ep, p, len); /* the sink's own entity */
	}
	return 0;
}

void onrp_cdd_seq_set(struct onrp_cdd *d, uint8_t seq)
{
	d->cdc.seq = seq;
	if (d->cdc.valid) {
		announce(d);
		owe_all(d);
	}
}
