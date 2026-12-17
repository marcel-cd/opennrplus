// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC multiplexing header, IE framing, padding and the IE iterator —
 * TS 103 636-4 cl. 6.3.4, 6.4.3.8.
 */

#include <string.h>

#include <onrp/mac/mux.h>
#include <onrp/mac/pdu.h>

#include "bits.h"

bool onrp_mac_ie_type_valid(uint8_t t)
{
	/* Table 6.3.4-2: 000111 and 011110..111101 reserved. */
	if (t <= ONRP_MAC_IE_UP_FLOW4 ||
	    (t >= ONRP_MAC_IE_NETWORK_BEACON && t <= ONRP_MAC_IE_ACCESS_TOKEN) ||
	    t == ONRP_MAC_IE_ESCAPE || t == ONRP_MAC_IE_TYPE_EXT) {
		return true;
	}
	switch (t) {
	/* Table 6.3.4-3 */
	case ONRP_MAC_IE_SHORT0_PADDING:
	case ONRP_MAC_IE_CONFIG_REQ:
	case ONRP_MAC_IE_KEEP_ALIVE:
	case ONRP_MAC_IE_SEC_INFO_SHORT:
	case ONRP_MAC_IE_SHORT0_ESCAPE:
	/* Table 6.3.4-4 */
	case ONRP_MAC_IE_SHORT1_PADDING:
	case ONRP_MAC_IE_RD_STATUS:
	case ONRP_MAC_IE_RD_CAP_SHORT:
	case ONRP_MAC_IE_ASSOC_CTRL:
	case ONRP_MAC_IE_APP_SEQ:
	case ONRP_MAC_IE_SHORT1_ESCAPE:
		return true;
	default:
		return false;
	}
}

static bool type_short(uint8_t t)
{
	return t >= 0x40;
}

int onrp_mac_mux_encode(const struct onrp_mac_mux *m, uint8_t *buf, size_t cap)
{
	struct mac_wr w = {buf, cap, 0};
	uint32_t field;

	TX_CHECK(m != NULL && onrp_mac_ie_type_valid(m->type));
	if (m->mac_ext == 3) {
		/* Fig. 6.3.4-1 a/b: MAC_Ext 11, length bit (bit 2), 5-bit
		 * type. The enum carries the length bit (0x20), so the
		 * octet is 0x80 | type. */
		TX_CHECK(type_short(m->type));
		TX_CHECK(m->len == ((m->type & 0x20) ? 1U : 0U));
		w8(&w, 0x80U | m->type);
		return wr_end(&w);
	}

	TX_CHECK(m->mac_ext <= 2 && !type_short(m->type));
	/* Option f: the length covers payload + the extension octet. */
	field = m->len + (m->type == ONRP_MAC_IE_TYPE_EXT ? 1U : 0U);
	w8(&w, ((uint32_t)m->mac_ext << 6) | m->type);
	switch (m->mac_ext) {
	case 0:
		/* Option c: no length; option f needs one. */
		TX_CHECK(m->type != ONRP_MAC_IE_TYPE_EXT);
		break;
	case 1:
		TX_CHECK(field <= 0xFFU); /* option d */
		w8(&w, field);
		break;
	default:
		TX_CHECK(field <= 0xFFFFU); /* option e */
		w16(&w, field);
		break;
	}
	if (m->type == ONRP_MAC_IE_TYPE_EXT) {
		w8(&w, m->ext_type);
	}
	return wr_end(&w);
}

int onrp_mac_mux_decode(const uint8_t *buf, size_t len, struct onrp_mac_mux *m)
{
	struct mac_rd r = {buf, len, 0};
	uint8_t o = r8(&r);
	uint32_t field = 0;

	memset(m, 0, sizeof(*m));
	m->mac_ext = o >> 6;
	if (m->mac_ext == 3) {
		m->type = 0x40U | (o & 0x3FU);
		m->len = (o >> 5) & 1U;
		return rd_short(&r) ? -EMSGSIZE : (int)r.n;
	}

	m->type = o & 0x3FU;
	if (m->mac_ext == 1) {
		field = r8(&r);
	} else if (m->mac_ext == 2) {
		field = r16(&r);
	}
	if (m->type == ONRP_MAC_IE_TYPE_EXT) {
		m->ext_type = r8(&r);
		if (rd_short(&r)) {
			return -EMSGSIZE;
		}
		/* Table 6.3.4-2: the extension octet follows a length. */
		RX_CHECK(m->mac_ext != 0 && field >= 1);
		field--;
	}
	m->len = (uint16_t)field;
	return rd_short(&r) ? -EMSGSIZE : (int)r.n;
}

int onrp_mac_padding_encode(size_t n, uint8_t *buf, size_t cap)
{
	struct mac_wr w = {buf, cap, 0};

	TX_CHECK(n >= 1 && n <= 0xFFFFU + 3U);
	if (n == 1) {
		w8(&w, 0xC0); /* MAC_Ext 11, no payload, type 00000 */
	} else if (n == 2) {
		w8(&w, 0xE0); /* MAC_Ext 11, 1-octet payload, type 00000 */
	} else if (n <= 0xFFU + 2U) {
		w8(&w, 0x40); /* MAC_Ext 01, type 000000 */
		w8(&w, n - 2);
	} else {
		w8(&w, 0x80); /* MAC_Ext 10, type 000000 */
		w16(&w, n - 3);
	}
	/* "The content of the padding IE is ignored": zeros. */
	while (w.n < n) {
		w8(&w, 0);
	}
	return wr_end(&w);
}

/* ---- Iterator ---------------------------------------------------------------- */

void onrp_mac_ie_iter_init(struct onrp_mac_ie_iter *it, const uint8_t *buf, size_t len,
			    size_t pos)
{
	it->buf = buf;
	it->len = len;
	it->pos = pos <= len ? pos : len;
}

/* MAC_Ext 00: "the IE type defines the length" (Table 6.3.4-1). Taken
 * from the IE's own content where it can be (impl., digest 2.3);
 * padding and MAC SDUs of a flow run to the end of the PDU (impl.). So
 * the radio's zero fill behind a plain PDU that was not padded (6.4.3.8)
 * reads as padding. */
static int ext00_len(uint8_t type, const uint8_t *p, size_t avail)
{
	struct onrp_mac_ie_val v;

	if (type <= ONRP_MAC_IE_UP_FLOW4) {
		return (int)avail;
	}
	return onrp_mac_ie_payload_decode(type, p, avail, &v);
}

static bool type_padding(uint8_t t)
{
	return t == ONRP_MAC_IE_PADDING || t == ONRP_MAC_IE_SHORT0_PADDING ||
	       t == ONRP_MAC_IE_SHORT1_PADDING;
}

static int stop(struct onrp_mac_ie_iter *it, int err)
{
	it->pos = it->len;
	return err;
}

int onrp_mac_ie_next(struct onrp_mac_ie_iter *it, struct onrp_mac_ie *ie)
{
	while (it->pos < it->len) {
		const uint8_t *p = it->buf + it->pos;
		size_t avail = it->len - it->pos;
		struct onrp_mac_mux m;
		size_t plen;
		int hlen = onrp_mac_mux_decode(p, avail, &m);

		if (hlen < 0) {
			return stop(it, hlen);
		}
		avail -= (size_t)hlen;
		if (m.mac_ext == 0) {
			int n = ext00_len(m.type, p + hlen, avail);

			if (n < 0) {
				return stop(it, n);
			}
			plen = (size_t)n;
		} else if (m.len > avail) {
			return stop(it, -EMSGSIZE);
		} else {
			plen = m.len;
		}
		it->pos += (size_t)hlen + plen;
		/* cl. 6.4.3.8: padding content is ignored. cl. 6.4.1: a
		 * reserved type is not acted on — skipped by its length. */
		if (type_padding(m.type) || !onrp_mac_ie_type_valid(m.type)) {
			continue;
		}
		ie->type = m.type;
		ie->mac_ext = m.mac_ext;
		ie->ext_type = m.ext_type;
		ie->payload = p + hlen;
		ie->len = (uint16_t)plen;
		return 1;
	}
	return 0;
}
