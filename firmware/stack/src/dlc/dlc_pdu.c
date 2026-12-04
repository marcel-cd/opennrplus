// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * DLC header (TS 103 636-5 5.3.1 - 5.3.3.1): service types 0 and 1 out,
 * types 0 to 3 in, complete SDUs and segments. See <onrp/dlc.h>.
 */

#include <errno.h>

#include <onrp/dlc.h>

int onrp_dlc_hdr0_encode(bool routed, uint8_t *buf, size_t cap)
{
	/* Figure 5.3.2-1: IE Type in bits 0-3, Reserved (0) in bits 4-7. */
	uint8_t t = routed ? ONRP_DLC_IE_DATA0_ROUTED : ONRP_DLC_IE_DATA0;

	if (buf == NULL) {
		return (int)ONRP_DLC_HDR0_LEN;
	}
	if (cap < ONRP_DLC_HDR0_LEN) {
		return -ENOBUFS;
	}
	buf[0] = (uint8_t)(t << 4);
	return (int)ONRP_DLC_HDR0_LEN;
}

int onrp_dlc_hdr1_encode(bool routed, uint8_t si, uint16_t sn, uint16_t offset, uint8_t *buf,
			 size_t cap)
{
	uint8_t t = routed ? ONRP_DLC_IE_DATA_ROUTED : ONRP_DLC_IE_DATA;
	/* 5.2.4: the offset travels with the last and the middle segments. */
	size_t n = si >= ONRP_DLC_SI_LAST ? ONRP_DLC_HDR1_SEG_LEN : ONRP_DLC_HDR1_LEN;

	if (si > ONRP_DLC_SI_MIDDLE || sn > ONRP_DLC_SN_MASK) {
		return -EINVAL;
	}
	if (buf == NULL) {
		return (int)n;
	}
	if (cap < n) {
		return -ENOBUFS;
	}
	/* Figure 5.3.3.1-1: IE Type (0-3) | SI (4-5) | SN bits 9-8 (6-7), SN 7-0. */
	buf[0] = (uint8_t)((t << 4) | (si << 2) | (sn >> 8));
	buf[1] = (uint8_t)sn;
	if (n == ONRP_DLC_HDR1_SEG_LEN) {
		buf[2] = (uint8_t)(offset >> 8);
		buf[3] = (uint8_t)offset;
	}
	return (int)n;
}

int onrp_dlc_hdr1_ext_encode(uint8_t si, uint16_t sn, uint16_t offset, uint8_t *buf, size_t cap)
{
	int n = onrp_dlc_hdr1_encode(true, si, sn, offset, buf, cap);

	if (n > 0 && buf != NULL) {
		buf[0] = (uint8_t)((ONRP_DLC_IE_DATA_EXT << 4) | (buf[0] & 0x0FU));
	}
	return n;
}

int onrp_dlc_pdu_decode(const uint8_t *buf, size_t len, struct onrp_dlc_pdu *p)
{
	size_t hdr;

	if (buf == NULL || p == NULL || len < 1) {
		return -EMSGSIZE;
	}
	*p = (struct onrp_dlc_pdu){.ie_type = (uint8_t)(buf[0] >> 4)};
	switch (p->ie_type) {
	case ONRP_DLC_IE_DATA0_ROUTED:
	case ONRP_DLC_IE_DATA0:
		hdr = ONRP_DLC_HDR0_LEN; /* the reserved bits 4-7 are ignored */
		p->routed = p->ie_type == ONRP_DLC_IE_DATA0_ROUTED;
		break;
	case ONRP_DLC_IE_DATA_ROUTED:
	case ONRP_DLC_IE_DATA:
	case ONRP_DLC_IE_DATA_EXT:
		/* Figure 5.3.3.1-1: SI in bits 4-5, Sequence number (10 bits)
		 * in bits 6-7 and the second octet. With a DLC Extension
		 * header (0110): the chain of dlc_ext.c follows (4.5d). */
		if (len < ONRP_DLC_HDR1_LEN) {
			return -EMSGSIZE;
		}
		hdr = ONRP_DLC_HDR1_LEN;
		p->service = 1;
		p->routed = p->ie_type == ONRP_DLC_IE_DATA_ROUTED;
		p->ext = p->ie_type == ONRP_DLC_IE_DATA_EXT;
		p->si = (uint8_t)((buf[0] >> 2) & 0x3U);
		p->sn = (uint16_t)(((buf[0] & 0x3U) << 8) | buf[1]);
		if (p->si >= ONRP_DLC_SI_LAST) {
			/* Figure 5.3.3.1-2: the Segmentation offset follows. */
			if (len < ONRP_DLC_HDR1_SEG_LEN) {
				return -EMSGSIZE;
			}
			hdr = ONRP_DLC_HDR1_SEG_LEN;
			p->offset = (uint16_t)((buf[2] << 8) | buf[3]);
		}
		break;
	case ONRP_DLC_IE_TIMERS:
	case ONRP_DLC_IE_DATA0_EXT:
	case ONRP_DLC_IE_ESCAPE:
		return -ENOTSUP;
	default:
		return -EBADMSG; /* 0111 - 1101, 1111: reserved */
	}
	p->sdu = &buf[hdr];
	p->sdu_len = len - hdr;
	return 0;
}
