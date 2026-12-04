// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ DLC: the DLC Extension header chain (TS 103 636-5 5.3.3.3 -
 * 5.3.3.6; plan 4.5d, rule D1) — the DLC SDU of IE Type 0110.
 *
 *   [ext | Next Hop Address IE]*  the downlink path from the second hop
 *   [ext | routing header]        5.3.4 (Figure 5.3.3.4-2)
 *   [ext | CVG PDU] or [ext | Route Register IE] or [ext | Route Error]
 *
 * Each element behind its DLC Extension header: DLC Ext (2 bits) |
 * Extension IE Type (6). Sent: DLC Ext 00 for all of them — the Next Hop
 * Address (4 octets), Route Register (4) and Route Error (5) IEs have a
 * fixed length, the routing header tells its own, the CVG PDU runs to
 * the end. Received: 01 / 10 (8 / 16-bit length) too. That the CVG PDU
 * also has its header (Extension IE Type 000001) is our reading of
 * Figure 5.3.3.5-2, where a Route Register IE takes its place (impl.).
 */

#include <errno.h>
#include <string.h>

#include <onrp/dlc.h>

#define EXT_HDR(t) ((uint8_t)(t))

static void w32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static uint32_t r32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static size_t tail_len(const struct onrp_dlc_ext *x)
{
	return x->kind == ONRP_DLC_EXT_CVG	 ? x->cvg_len
	       : x->kind == ONRP_DLC_EXT_ROUTE_REG ? 4U
						   : 5U;
}

int onrp_dlc_ext_encode(const struct onrp_dlc_ext *x, uint8_t *buf, size_t cap)
{
	int rh = x != NULL ? onrp_dlc_route_len(&x->route) : -EINVAL;
	size_t n, at = 0;

	if (rh < 0 || x->n_hops > ONRP_DLC_NEXT_HOPS_MAX ||
	    (x->kind != ONRP_DLC_EXT_CVG && x->kind != ONRP_DLC_EXT_ROUTE_REG &&
	     x->kind != ONRP_DLC_EXT_ROUTE_ERR) ||
	    (x->kind == ONRP_DLC_EXT_CVG && x->cvg == NULL && x->cvg_len != 0)) {
		return -EINVAL;
	}
	n = (size_t)x->n_hops * 5U + 1U + (size_t)rh + 1U + tail_len(x);
	if (buf == NULL) {
		return (int)n;
	}
	if (cap < n) {
		return -ENOBUFS;
	}
	for (uint8_t i = 0; i < x->n_hops; i++) {
		buf[at++] = EXT_HDR(ONRP_DLC_EXT_NEXT_HOP);
		w32(&buf[at], x->hop[i]);
		at += 4U;
	}
	buf[at++] = EXT_HDR(ONRP_DLC_EXT_ROUTE);
	at += (size_t)onrp_dlc_route_encode(&x->route, &buf[at], cap - at);
	buf[at++] = EXT_HDR(x->kind);
	if (x->kind == ONRP_DLC_EXT_CVG) {
		if (x->cvg_len != 0) {
			memcpy(&buf[at], x->cvg, x->cvg_len);
		}
	} else if (x->kind == ONRP_DLC_EXT_ROUTE_REG) {
		w32(&buf[at], x->sr_id);
	} else {
		buf[at] = x->err_reason;
		w32(&buf[at + 1U], x->err_addr);
	}
	return (int)n;
}

/* One element's header: its type, the payload's position and length
 * (fixed: want; 0 = the routing header's or the rest). */
static int element(const uint8_t *buf, size_t len, size_t *at, uint8_t *type, size_t *plen,
		   size_t want)
{
	uint8_t e;

	if (*at >= len) {
		return -EMSGSIZE;
	}
	e = buf[*at] >> 6;
	*type = buf[*at] & 0x3FU;
	(*at)++;
	if (e == 3U) {
		return -EBADMSG;
	}
	if (e == 0U) {
		*plen = want != 0 ? want : len - *at;
	} else if (e == 1U) {
		if (*at + 1U > len) {
			return -EMSGSIZE;
		}
		*plen = buf[(*at)++];
	} else {
		if (*at + 2U > len) {
			return -EMSGSIZE;
		}
		*plen = ((size_t)buf[*at] << 8) | buf[*at + 1U];
		*at += 2U;
	}
	return *at + *plen <= len ? 0 : -EMSGSIZE;
}

int onrp_dlc_ext_decode(const uint8_t *buf, size_t len, struct onrp_dlc_ext *x)
{
	size_t at = 0, plen;
	uint8_t type;
	int err, k;

	if (buf == NULL || x == NULL) {
		return -EMSGSIZE;
	}
	*x = (struct onrp_dlc_ext){0};
	for (;;) {
		size_t mark = at;

		if (at >= len) {
			return -EMSGSIZE;
		}
		type = buf[at] & 0x3FU;
		err = element(buf, len, &at, &type, &plen, type == ONRP_DLC_EXT_NEXT_HOP ? 4U : 0U);
		if (err) {
			return err;
		}
		if (type != ONRP_DLC_EXT_NEXT_HOP) {
			at = mark; /* the routing header next */
			break;
		}
		if (plen != 4U || x->n_hops == ONRP_DLC_NEXT_HOPS_MAX) {
			return -EBADMSG;
		}
		x->hop[x->n_hops++] = r32(&buf[at]);
		at += 4U;
	}
	err = element(buf, len, &at, &type, &plen, 0U);
	if (err || type != ONRP_DLC_EXT_ROUTE) {
		return err ? err : -EBADMSG;
	}
	k = onrp_dlc_route_decode(&buf[at], plen, &x->route);
	if (k < 0) {
		return k;
	}
	at += (size_t)k;
	if (at >= len) {
		return -EBADMSG; /* nothing after the routing header */
	}
	type = buf[at] & 0x3FU;
	err = element(buf, len, &at, &type, &plen,
		      type == ONRP_DLC_EXT_ROUTE_REG ? 4U : type == ONRP_DLC_EXT_ROUTE_ERR ? 5U : 0U);
	if (err) {
		return err;
	}
	x->kind = type;
	if (type == ONRP_DLC_EXT_CVG) {
		x->cvg = &buf[at];
		x->cvg_len = plen;
	} else if (type == ONRP_DLC_EXT_ROUTE_REG && plen == 4U) {
		x->sr_id = r32(&buf[at]);
	} else if (type == ONRP_DLC_EXT_ROUTE_ERR && plen == 5U) {
		x->err_reason = buf[at];
		x->err_addr = r32(&buf[at + 1U]);
	} else {
		return -EBADMSG;
	}
	return 0;
}
