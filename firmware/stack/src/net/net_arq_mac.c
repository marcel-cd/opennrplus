// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: QoS 1 on the MAC core (net_arq.c has the rules) —
 * the feedback owed goes out, the SDUs whose wait is over go out again,
 * the finished ones are reported. Driven by onrp_net_arq_poll(): after
 * every indication of the MAC and at onrp_net_arq_due_us().
 */

#include <errno.h>

#include <onrp/mac/core.h>

#include "net_priv.h"

void net_arq_flush(struct onrp_net *n, struct onrp_mac *mac)
{
	for (unsigned int i = 0; i < ONRP_NET_FB_MAX; i++) {
		struct onrp_net_fb *e = &n->fb[i];
		uint8_t cvg[ONRP_CVG_ARQ_FB_LEN];
		int err;

		if (!e->used) {
			continue;
		}
		if (e->mac == NULL) {
			e->mac = mac; /* back the way its SDU came */
		}
		if (e->mac == NULL) {
			continue;
		}
		(void)onrp_cvg_arq_fb_encode(e->ep, e->nack, e->sn, cvg, sizeof(cvg));
		err = net_ctl_send(n, e->mac, e->dst, e->ep, cvg, sizeof(cvg));
		if (err == -ENOBUFS) {
			continue; /* at the next poll */
		}
		/* Sent, or no way there now: its sender repeats, we answer then. */
		e->used = false;
		n->stats.fb_out += err == 0 ? 1U : 0U;
	}
}

static bool finished(struct onrp_net *n, struct onrp_net_txq *q, struct onrp_net_tx *done)
{
	if (q->mac_handle != 0 || (q->arq != NET_ARQ_OK && q->arq != NET_ARQ_LOST)) {
		return false; /* a PDU of it is still with the MAC */
	}
	*done = (struct onrp_net_tx){
		.handle = q->handle, .dst = q->dst, .delivered = q->arq == NET_ARQ_OK,
		.expired = q->arq == NET_ARQ_LOST, .arq = true, .segs = q->segs, .retx = q->retx,
	};
	if (q->arq == NET_ARQ_OK) {
		n->stats.arq_ok++;
		n->stats.out++;
	} else {
		n->stats.arq_lost++;
		n->stats.lost++;
	}
	q->used = false;
	return true;
}

/* The ARQ Poll IE for a long SDU whose feedback has not come (net_arq.c);
 * sent or not (no buffer, no way there now), the next one after the
 * doubled wait. */
static void ask(struct onrp_net *n, struct onrp_net_txq *q, struct onrp_mac *mac, uint64_t now)
{
	uint8_t cvg[ONRP_CVG_ARQ_POLL_LEN];

	(void)onrp_cvg_arq_poll_encode(q->ep, q->cvg_sn, cvg, sizeof(cvg));
	if (net_ctl_send(n, mac, q->dst, q->ep, cvg, sizeof(cvg)) == 0) {
		n->stats.arq_polls++;
	}
	net_arq_wait(n, q, now);
}

int onrp_net_arq_poll(struct onrp_net *n, struct onrp_net_tx *done)
{
	if (n == NULL || done == NULL) {
		return 0;
	}
	net_arq_flush(n, NULL);
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];
		struct onrp_mac *mac = (struct onrp_mac *)q->mac;
		uint64_t now;

		if (!q->used || q->ctl || q->arq == NET_ARQ_NO) {
			continue;
		}
		now = net_now_us(mac);
		/* 6.2.11: its lifetime is over — unless a PDU of it is on air. */
		if ((q->arq == NET_ARQ_WAIT || (q->arq == NET_ARQ_SEND && q->mac_handle == 0)) &&
		    now >= q->arq_end_us) {
			q->arq = NET_ARQ_LOST;
		}
		if (finished(n, q, done)) {
			net_pump(n, mac); /* a buffer is free: what waited for one */
			return 1;
		}
		if (q->arq == NET_ARQ_WAIT && now >= q->arq_due_us) {
			q->arq_tries += q->arq_tries < UINT8_MAX ? 1U : 0U;
			if (q->arq_long && !q->arq_nack) {
				ask(n, q, mac, now); /* a long one: is it there? */
				continue;
			}
			q->arq = NET_ARQ_SEND;
			q->arq_nack = false;
			n->stats.arq_retx++;
			net_pump(n, mac);
		}
	}
	return 0;
}

uint64_t onrp_net_arq_due_us(const struct onrp_net *n)
{
	uint64_t at = 0;

	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		const struct onrp_net_txq *q = &n->tx[i];
		uint64_t t;

		if (!q->used || q->ctl || q->arq == NET_ARQ_NO) {
			continue;
		}
		if (q->arq == NET_ARQ_OK || q->arq == NET_ARQ_LOST) {
			if (q->mac_handle == 0) {
				return 1; /* to report: now */
			}
			continue; /* once the MAC gives its PDU back */
		}
		t = q->arq == NET_ARQ_WAIT && q->arq_due_us < q->arq_end_us ? q->arq_due_us
									    : q->arq_end_us;
		if (t == 0) {
			return 1;
		}
		if (at == 0 || t < at) {
			at = t;
		}
	}
	return at;
}
