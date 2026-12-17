// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: text for logs and shells (<onrp/net.h>).
 */

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>

#include <onrp/mac/core.h>
#include <onrp/net.h>
#include <onrp/util.h>

#include "net_priv.h"

static size_t fmt(char *buf, size_t cap, size_t at, const char *f, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 4, 5)))
#endif
	;

static size_t fmt(char *buf, size_t cap, size_t at, const char *f, ...)
{
	va_list ap;
	int n;

	va_start(ap, f);
	n = vsnprintf(at < cap ? buf + at : NULL, at < cap ? cap - at : 0, f, ap);
	va_end(ap);
	return n > 0 ? (size_t)n : 0;
}

static bool printable(const uint8_t *p, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		if (p[i] < 0x20 || p[i] >= 0x7F) {
			return false;
		}
	}
	return len > 0;
}

int onrp_net_rx_format(const struct onrp_net_rx *rx, char *buf, size_t cap)
{
	size_t n;

	if (rx->src == 0xFFFFFFFEU) {
		n = fmt(buf, cap, 0, "from the backend");
	} else {
		n = fmt(buf, cap, 0, "from 0x%08x", (unsigned int)rx->src);
	}
	if (rx->peer != rx->src) {
		n += fmt(buf, cap, n, " via 0x%08x", (unsigned int)rx->peer);
	}
	n += fmt(buf, cap, n, " on endpoint 0x%04x (%s)", rx->ep, onrp_cvg_ep_name(rx->ep));
	if (rx->has_sn) {
		n += fmt(buf, cap, n, " #%u", rx->sn);
	}
	if (rx->segs > 1) {
		n += fmt(buf, cap, n, " in %u segments", rx->segs);
	}
	n += fmt(buf, cap, n, ", %u octets, RSSI %d dBm: ", (unsigned int)rx->len,
		 rx->rssi_2 / 2);
	if (printable(rx->data, rx->len)) {
		return (int)(n + fmt(buf, cap, n, "\"%.*s\"", (int)rx->len, (const char *)rx->data));
	}
	for (size_t i = 0; i < rx->len && n + 3U < cap; i++) {
		n += fmt(buf, cap, n, "%02x", rx->data[i]);
	}
	return (int)n;
}

int onrp_net_stats_format(const struct onrp_net_stats *s, char *buf, size_t cap)
{
	return (int)fmt(buf, cap, 0,
			"DLC/CVG: in %u, out %u, PDUs out %u (+%u again), segments in %u, "
			"unknown endpoint %u, too long %u, bad header %u, not ours %u, "
			"duplicates %u, discarded %u, not join %u, expired %u, lost %u, one node's share full %u; "
			"relayed up %u, down %u, dropped %u; QoS 1: confirmed %u, sent again %u, "
			"asked %u, given up %u, feedback out %u, in %u",
			(unsigned int)s->in, (unsigned int)s->out, (unsigned int)s->pdu_out,
			(unsigned int)s->retx, (unsigned int)s->seg_in,
			(unsigned int)s->unknown_ep, (unsigned int)s->too_long,
			(unsigned int)s->bad_hdr, (unsigned int)s->not_ours, (unsigned int)s->dup,
			(unsigned int)s->discarded, (unsigned int)s->join_only,
			(unsigned int)s->expired, (unsigned int)s->lost, (unsigned int)s->share_full,
			(unsigned int)s->relay_up, (unsigned int)s->relay_down,
			(unsigned int)s->relay_drop, (unsigned int)s->arq_ok,
			(unsigned int)s->arq_retx, (unsigned int)s->arq_polls,
			(unsigned int)s->arq_lost,
			(unsigned int)s->fb_out, (unsigned int)s->fb_in);
}

int onrp_net_tx_format(const struct onrp_net *n, unsigned int i, char *buf, size_t cap)
{
	static const char *const arq[] = {"", ", QoS 1 on its way", ", QoS 1 waits for feedback",
					  ", QoS 1 confirmed", ", QoS 1 given up"};
	const struct onrp_net_txq *q;
	size_t k;

	if (n == NULL || i >= ONRP_NET_TX_BUFS) {
		return -ENOENT;
	}
	q = &n->tx[i];
	if (!q->used) {
		return 0;
	}
	k = fmt(buf, cap, 0, "%u: data %u to 0x%08x", i, (unsigned int)q->handle,
		(unsigned int)q->dst);
	if (q->peer != q->dst) {
		k += fmt(buf, cap, k, " via 0x%08x", (unsigned int)q->peer);
	}
	k += fmt(buf, cap, k, ", endpoint 0x%04x (%s), %u of %u octets out (%u-octet buffer)",
		 q->ep, onrp_cvg_ep_name(q->ep), q->off, q->len, q->cap);
	k += fmt(buf, cap, k, ", %u PDU(s), %u again, %s%s%s", q->segs, q->retx,
		 q->mac_handle != 0U ? "a PDU in the MAC" : "none in the MAC",
		 q->arq < ONRP_ARRAY_SIZE(arq) ? arq[q->arq] : ", QoS 1 ?",
		 q->ctl ? ", ARQ signalling" : "");
	if (q->mac != NULL) {
		uint64_t now = net_now_us((const struct onrp_mac *)q->mac);

		k += fmt(buf, cap, k, ", came %llu ms ago",
			 (unsigned long long)((now - q->in_us) / 1000U));
	}
	return (int)k;
}
