// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC Header Type and the four MAC common headers — TS 103 636-4
 * cl. 6.3.2, 6.3.3.
 */

#include <string.h>

#include <onrp/mac/hdr.h>

#include "bits.h"

int onrp_mac_hdr_encode(const struct onrp_mac_hdr *h, uint8_t *buf, size_t cap)
{
	struct mac_wr w = {buf, cap, 0};

	TX_CHECK(h != NULL);
	TX_CHECK(h->sec <= ONRP_MAC_SEC_WITH_IE); /* Table 6.3.2-1: 11 reserved */
	/* Fig. 6.3.2-1: Version (bits 0-1) = 00 (cl. 6.3.2 "shall be set
	 * to 00"), MAC security (2-3), MAC Header Type (4-7). */
	w8(&w, ((uint32_t)h->sec << 4) | h->type);

	switch (h->type) {
	case ONRP_MAC_HDR_DATA:
		/* Fig. 6.3.3.1-1: Reserved (3), Reset (1), Sequence number (12). */
		TX_CHECK(h->sn <= ONRP_MAC_SN_MAX);
		w16(&w, ((uint32_t)h->reset << 12) | h->sn);
		break;
	case ONRP_MAC_HDR_BEACON:
		/* Fig. 6.3.3.2-1: Network ID 24 MSB (≠ 0, cl. 4.2.3.1),
		 * Transmitter Address = own Long RD ID. */
		TX_CHECK(h->nid_msb24 != 0 && h->nid_msb24 <= 0xFFFFFFU);
		TX_CHECK(tx_id_valid(h->tx_addr));
		w8(&w, h->nid_msb24 >> 16);
		w16(&w, h->nid_msb24);
		w32(&w, h->tx_addr);
		break;
	case ONRP_MAC_HDR_UNICAST:
		/* Fig. 6.3.3.3-1: Reserved (2), DWA (1), Reset (1), SN (12),
		 * Receiver Address, Transmitter Address. */
		TX_CHECK(h->sn <= ONRP_MAC_SN_MAX);
		TX_CHECK(long_id_valid(h->rx_addr) && tx_id_valid(h->tx_addr));
		w16(&w, ((uint32_t)h->dwa << 13) | ((uint32_t)h->reset << 12) | h->sn);
		w32(&w, h->rx_addr);
		w32(&w, h->tx_addr);
		break;
	case ONRP_MAC_HDR_RD_BROADCAST:
		/* Fig. 6.3.3.4-1: Reserved (3), Reset (1), SN (12),
		 * Transmitter Address. */
		TX_CHECK(h->sn <= ONRP_MAC_SN_MAX);
		TX_CHECK(tx_id_valid(h->tx_addr));
		w16(&w, ((uint32_t)h->reset << 12) | h->sn);
		w32(&w, h->tx_addr);
		break;
	default:
		/* Escape (1111) has no defined content; 0100..1110 reserved. */
		return -EINVAL;
	}
	return wr_end(&w);
}

/* Fields of the 12-bit-SN octet pair: Reset (bit 3), SN (bits 4-15). */
static void dec_sn(struct mac_rd *r, struct onrp_mac_hdr *h)
{
	uint16_t v = r16(r);

	h->dwa = (v >> 13) & 1; /* Unicast only; reserved (ignored) elsewhere */
	h->reset = (v >> 12) & 1;
	h->sn = v & ONRP_MAC_SN_MAX;
}

int onrp_mac_hdr_decode(const uint8_t *buf, size_t len, struct onrp_mac_hdr *h)
{
	struct mac_rd r = {buf, len, 0};
	uint8_t o = r8(&r);

	memset(h, 0, sizeof(*h));
	if (rd_short(&r)) {
		return -EMSGSIZE;
	}
	/* cl. 6.3.2: only Version 00 is defined. */
	RX_CHECK((o >> 6) == 0);
	h->sec = (o >> 4) & 0x3;
	h->type = o & 0xF;
	RX_CHECK(h->sec != 3); /* Table 6.3.2-1: reserved */

	switch (h->type) {
	case ONRP_MAC_HDR_DATA:
		dec_sn(&r, h);
		h->dwa = false;
		break;
	case ONRP_MAC_HDR_BEACON:
		h->nid_msb24 = (uint32_t)r8(&r) << 16;
		h->nid_msb24 |= r16(&r);
		h->tx_addr = r32(&r);
		break;
	case ONRP_MAC_HDR_UNICAST:
		dec_sn(&r, h);
		h->rx_addr = r32(&r);
		h->tx_addr = r32(&r);
		break;
	case ONRP_MAC_HDR_RD_BROADCAST:
		dec_sn(&r, h);
		h->dwa = false;
		h->tx_addr = r32(&r);
		break;
	case ONRP_MAC_HDR_ESCAPE:
		return -ENOTSUP; /* Table 6.3.2-2: defined, content not */
	default:
		return -EBADMSG; /* Table 6.3.2-2: reserved */
	}
	if (rd_short(&r)) {
		return -EMSGSIZE;
	}
	if (h->type == ONRP_MAC_HDR_BEACON) {
		RX_CHECK(h->nid_msb24 != 0); /* cl. 4.2.3.1 */
	}
	if (h->type == ONRP_MAC_HDR_UNICAST) {
		RX_CHECK(long_id_valid(h->rx_addr));
	}
	if (h->type != ONRP_MAC_HDR_DATA) {
		RX_CHECK(tx_id_valid(h->tx_addr));
	}
	return (int)r.n;
}
