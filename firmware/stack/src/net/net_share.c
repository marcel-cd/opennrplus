// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: the send buffers shared by the far ends of a cell
 * (<onrp/net.h>, impl.). An FT sends to many — the sink to every node, a
 * router to its children. One far end that cannot be reached (a node that
 * does not listen, one gone) must not hold every buffer: then nothing
 * goes down to any of them any more.
 *
 *  - One far end holds all but two of the send buffers at most
 *    (net_share_full()): a node that sleeps has a few waiting by nature
 *    (it listens every few seconds), and the two keep the others' way
 *    free — also for QoS 1, which needs one more free (net_mac.c).
 *  - A message that says the same again — the latest of something, the
 *    CDD content (TS 103 636-5 C.2.3.1) — replaces the one still waiting
 *    for that far end instead of queueing behind it
 *    (onrp_net_send_latest()).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/net.h>

#include "net_priv.h"

bool net_share_full(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst)
{
	unsigned int k = 0;

	/* A node's own uplink has one far end: all its buffers are its. */
	if (!n->sink && mac != n->down) {
		return false;
	}
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		k += n->tx[i].used && !n->tx[i].ctl && n->tx[i].dst == dst ? 1U : 0U;
	}
	return k + 2U >= ONRP_NET_TX_BUFS;
}

int onrp_net_handle_new(struct onrp_net *n)
{
	n->tx_seq = n->tx_seq >= 0x7FFFFFFFU ? 1U : n->tx_seq + 1U;
	return (int)n->tx_seq;
}

bool onrp_net_pending(const struct onrp_net *n, int handle)
{
	for (unsigned int i = 0; n != NULL && i < ONRP_NET_TX_BUFS; i++) {
		if (n->tx[i].used && (int)n->tx[i].handle == handle) {
			return true;
		}
	}
	return false;
}

int onrp_net_send_latest(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
			 const uint8_t *payload, size_t len)
{
	if (n == NULL || mac == NULL || (payload == NULL && len != 0)) {
		return -EINVAL;
	}
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];

		if (!q->used || q->ctl || q->mac != mac || q->dst != dst || q->ep != ep) {
			continue;
		}
		/* Not begun: the new content in its place. On its way: the
		 * new content after it (the caller keeps it). */
		if (q->pdu_live || q->segs != 0U || q->mac_handle != 0U || q->arq != 0U) {
			return -EBUSY;
		}
		if (len > q->cap) {
			break; /* a second one: the new content does not fit this */
		}
		if (len != 0U) { /* none: payload may be NULL, which memcpy() must not get */
			memcpy(q->sdu, payload, len);
		}
		q->len = (uint16_t)len;
		return (int)q->handle;
	}
	return onrp_net_send(n, mac, dst, ep, payload, len);
}
