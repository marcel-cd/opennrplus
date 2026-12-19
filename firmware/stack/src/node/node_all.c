// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: a message to all (<onrp/node_all.h>, rule M1). In the caller's
 * thread or the radio's context, under the environment's lock.
 *
 *  - The sink's app gives it (onrp_sink_broadcast(), node_all_api.c), or
 *    a node through the sink (node_peer_sink.c, from that node): held,
 *    owed to every child the sink has now.
 *  - What is owed goes when the data service has a buffer, to the child
 *    as a message to a neighbour (node_svc_send()): the link confirms it
 *    and holds it for a child that sleeps.
 *  - A node takes it from its parent only: a number it has seen is a
 *    second copy (after a change of parent) and goes; else its app gets
 *    it, broadcast set, and a node with a cell holds it for its children.
 *    The node that sent it gets its own back: it hands it on only.
 *    Two are held: a third pushes the oldest out.
 *  - A child that comes while one is held is owed it too. One that is
 *    not reached within ONRP_NODE_ALL_LIFE_MS misses it.
 *  - Done — nothing owed, no copy on its way — the sink's app hears it
 *    (the sent hook): delivered when every child took it.
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg/ep.h>
#include <onrp/util.h>

#include "node_priv.h"

#define NONE ONRP_NODE_ALL_HELD

static void owe(struct onrp_node_all_msg *m, uint32_t child)
{
	for (uint8_t i = 0; i < m->n_owed; i++) {
		if (m->owed[i] == child) {
			return;
		}
	}
	if (m->n_owed < ONRP_NODE_ALL_KIDS) {
		m->owed[m->n_owed++] = child;
	}
}

static int owe_all(struct onrp_node *n, struct onrp_node_all_msg *m)
{
	uint32_t ids[ONRP_NODE_ALL_KIDS];
	int k = node_svc_children(n, ids, ONRP_NODE_ALL_KIDS);

	for (int i = 0; i < k; i++) {
		owe(m, ids[i]);
	}
	return k < 0 ? 0 : k;
}

/* Copies of message ix on their way. */
static unsigned int on_way(const struct onrp_node_all *a, uint8_t ix)
{
	unsigned int k = 0;

	for (uint8_t i = 0; i < a->n_way; i++) {
		k += a->way[i].msg == ix;
	}
	return k;
}

/* Message ix ends: its copies on their way count for nothing. */
static void end(struct onrp_node *n, uint8_t ix, bool tell)
{
	struct onrp_node_all *a = &n->all;
	struct onrp_node_all_msg *m = &a->msg[ix];
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_SENT};

	for (uint8_t i = 0; i < a->n_way; i++) {
		a->way[i].msg = a->way[i].msg == ix ? NONE : a->way[i].msg;
	}
	if (tell && m->handle != 0) {
		e.sent.handle = m->handle;
		e.sent.delivered = !m->failed && m->got != 0U;
		node_post(n, &e);
	}
	m->used = false;
}

/* A place for a new one: a free one, else the oldest's. */
static uint8_t place(struct onrp_node *n)
{
	struct onrp_node_all *a = &n->all;
	uint8_t old = 0;

	for (uint8_t i = 0; i < ONRP_NODE_ALL_HELD; i++) {
		if (!a->msg[i].used) {
			return i;
		}
		old = a->msg[i].until_ms < a->msg[old].until_ms ? i : old;
	}
	a->dropped += a->msg[old].n_owed;
	end(n, old, false);
	return old;
}

struct onrp_node_all_msg *node_all_hold(struct onrp_node *n, uint16_t ep, uint16_t seq,
					uint8_t hops, const uint8_t *data, size_t len)
{
	struct onrp_node_all_msg *m = &n->all.msg[place(n)];

	*m = (struct onrp_node_all_msg){.used = true, .ep = ep, .seq = seq, .hops = hops,
					.len = (uint8_t)len,
					.until_ms = node_ms(n) + ONRP_NODE_ALL_LIFE_MS};
	memcpy(m->data, data, len);
	if (owe_all(n, m) == 0) {
		m->used = false; /* no child to give it to */
		return NULL;
	}
	return m;
}

static bool seen(struct onrp_node_all *a, uint16_t seq)
{
	for (uint8_t i = 0; i < a->n_seen; i++) {
		if (a->seen[i] == seq) {
			return true;
		}
	}
	a->seen[a->seen_at] = seq;
	a->seen_at = (uint8_t)((a->seen_at + 1U) % ONRP_NODE_ALL_SEEN);
	a->n_seen = (uint8_t)ONRP_MIN(a->n_seen + 1U, ONRP_NODE_ALL_SEEN);
	return false;
}

void node_all_rx(struct onrp_node *n, struct onrp_mac *mac, const struct onrp_net_rx *rx)
{
	struct onrp_node_all *a = &n->all;
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_DATA};
	const uint8_t *p = rx->data;
	const size_t hdr = rx->len != 0U && p[0] == 1U ? ONRP_NODE_ALL_HDR_FROM : ONRP_NODE_ALL_HDR;
	size_t len = rx->len - ONRP_MIN(rx->len, hdr);
	struct onrp_node_all_msg *m;
	uint32_t from = 0U;
	uint16_t ep, seq;
	uint8_t up = 0U;

	if (mac != n->pt || n->pt == NULL || len == 0 || len > ONRP_NODE_ALL_MAX || p[0] > 1U) {
		return; /* from its parent only; a version it does not know */
	}
	ep = (uint16_t)(p[1] << 8 | p[2]);
	seq = (uint16_t)(p[3] << 8 | p[4]);
	if (seen(a, seq)) {
		a->dup++;
		return;
	}
	a->in++;
	if (hdr == ONRP_NODE_ALL_HDR_FROM) {
		from = node_peer_get32(&p[6]);
		up = p[10];
	}
	if (node_on(n->ft) && p[5] < ONRP_NET_HOP_LIMIT) {
		m = node_all_hold(n, ep, seq, (uint8_t)(p[5] + 1U), &p[hdr], len);
		if (m != NULL) {
			m->from = from;
			m->up = up;
		}
	}
	/* The sender's own comes back down to it too: handed on, not taken. */
	if (from != n->net.long_id && node_all_ep(n, ep) == 0) {
		e.msg = (struct onrp_node_msg){.endpoint = ep,
					       .from = from != 0U ? from : ONRP_NODE_BACKEND,
					       .data = &p[hdr], .len = len,
					       .rssi_dbm = (int16_t)(rx->rssi_2 / 2),
					       .snr_db = (int8_t)(rx->snr / 4),
					       .tx_power_dbm = rx->tx_power_dbm,
					       .delay_ms = ONRP_NODE_DELAY_UNKNOWN,
					       .hops = (uint8_t)(p[5] + up), .broadcast = true};
		node_post(n, &e);
	}
}

bool node_all_sent(struct onrp_node *n, int handle, bool delivered)
{
	struct onrp_node_all *a = &n->all;

	for (uint8_t i = 0; i < a->n_way; i++) {
		if (a->way[i].handle != handle) {
			continue;
		}
		if (a->way[i].msg != NONE) {
			struct onrp_node_all_msg *m = &a->msg[a->way[i].msg];

			m->got += delivered;
			m->failed |= !delivered;
			a->lost += !delivered;
		}
		a->way[i] = a->way[--a->n_way];
		return true;
	}
	return false;
}

void node_all_child(struct onrp_node *n, uint32_t child, bool came)
{
	for (uint8_t k = 0; k < ONRP_NODE_ALL_HELD; k++) {
		struct onrp_node_all_msg *m = &n->all.msg[k];

		if (!m->used) {
			continue;
		}
		if (came) {
			owe(m, child);
			continue;
		}
		for (uint8_t i = 0; i < m->n_owed; i++) {
			if (m->owed[i] == child) {
				m->owed[i] = m->owed[--m->n_owed];
				m->failed = true;
				break;
			}
		}
	}
}

/* What message ix owes, as far as the data service takes it now: false
 * when it has no buffer left. */
static bool give(struct onrp_node *n, uint8_t ix)
{
	struct onrp_node_all *a = &n->all;
	struct onrp_node_all_msg *m = &a->msg[ix];
	const size_t hdr = m->from != 0U ? ONRP_NODE_ALL_HDR_FROM : ONRP_NODE_ALL_HDR;
	uint8_t pdu[ONRP_NODE_ALL_HDR_FROM + ONRP_NODE_ALL_MAX] = {
		m->from != 0U, (uint8_t)(m->ep >> 8), (uint8_t)m->ep, (uint8_t)(m->seq >> 8),
		(uint8_t)m->seq, m->hops};

	if (m->from != 0U) {
		node_peer_put32(&pdu[6], m->from);
		pdu[10] = m->up;
	}
	memcpy(&pdu[hdr], m->data, m->len);
	for (uint8_t i = 0; i < m->n_owed;) {
		int r = a->n_way < ONRP_NODE_ALL_WAY
				? node_svc_send(n, m->owed[i], ONRP_CVG_EP_ALL, pdu,
						hdr + (size_t)m->len)
				: -ENOBUFS;

		if (r == -ENOBUFS) {
			return false;
		}
		if (r == -EAGAIN) {
			i++; /* its link not up yet: owed still */
			continue;
		}
		if (r > 0) {
			a->way[a->n_way].child = m->owed[i];
			a->way[a->n_way].handle = r;
			a->way[a->n_way++].msg = ix;
			a->out++;
		} else {
			m->failed = true;
			a->lost++;
		}
		m->owed[i] = m->owed[--m->n_owed];
	}
	return true;
}

uint64_t node_all_poll(struct onrp_node *n, uint64_t now)
{
	struct onrp_node_all *a = &n->all;
	uint8_t first = a->msg[1].used && (!a->msg[0].used ||
					   a->msg[1].until_ms < a->msg[0].until_ms);
	bool room = true;
	uint64_t due = 0;

	/* A copy on its way and gone without a report (its link reset). */
	for (uint8_t i = 0; i < a->n_way;) {
		if (onrp_net_pending(&n->net, a->way[i].handle)) {
			i++;
		} else {
			(void)node_all_sent(n, a->way[i].handle, false);
		}
	}
	for (uint8_t k = 0; k < ONRP_NODE_ALL_HELD; k++) {
		uint8_t ix = (uint8_t)((first + k) % ONRP_NODE_ALL_HELD); /* the older first */
		struct onrp_node_all_msg *m = &a->msg[ix];

		if (!m->used) {
			continue;
		}
		if (now >= m->until_ms && m->n_owed + on_way(a, ix) != 0U) {
			/* Its time is over: who has it not misses it — a copy
			 * for a child that never wakes waits on in its buffer
			 * until that link ends, and counts for nothing. */
			a->lost += m->n_owed + on_way(a, ix);
			m->n_owed = 0;
			m->failed = true;
			end(n, ix, true);
			continue;
		}
		room = room && give(n, ix);
		if (m->n_owed == 0U && on_way(a, ix) == 0U) {
			end(n, ix, true);
		} else {
			uint64_t t = now + (m->n_owed != 0U ? 500U : 5000U); /* again; the check above */

			t = ONRP_MIN(t, m->until_ms);
			due = due == 0U || t < due ? t : due;
		}
	}
	return due;
}

void node_all_reset(struct onrp_node *n)
{
	struct onrp_node_all *a = &n->all;

	for (uint8_t k = 0; k < ONRP_NODE_ALL_HELD; k++) {
		if (a->msg[k].used) {
			a->msg[k].failed = true;
			end(n, k, true); /* the sink's app hears: not delivered */
		}
	}
	a->n_way = 0;
}
