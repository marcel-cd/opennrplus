// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG PDU codec (TS 103 636-5 6.3), transmission: the Data EP IE of
 * service type 2 (6.2.7, 6.3.5) and the transparent pair (6.2.3), and
 * the endpoint names. See <onrp/cvg.h>; reception: cvg_pdu.c.
 *
 * Data EP IE as sent (header format 1, 6.3.2):
 *   octet 0     CVG Ext (01: 8-bit length, 10: 16-bit) | MT 0 | IE Type 00010
 *   1 [..2]     Length: the octets after it (6.3.4)
 *   +0..1       Endpoint mux
 *   +2..3       SI (0-1) | SLI 0 (2) | Resv (3) | Sequence number (12)
 *   [+4..5]     Segmentation offset, SI 10 / 11
 *   ...         payload
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg.h>

#define EP_SN_LEN 4U /* Endpoint mux + SI / SLI / SN */
#define OFF_LEN   2U
#define LEN8_MAX  255U

int onrp_cvg_ep_encode(uint16_t ep, const uint8_t *payload, size_t len, uint8_t *buf,
		       size_t cap)
{
	size_t n = ONRP_CVG_EP_OVERHEAD + len;

	if (payload == NULL && len != 0) {
		return -EINVAL;
	}
	if (buf == NULL) {
		return (int)n;
	}
	if (cap < n) {
		return -ENOBUFS;
	}
	/* 6.2.4.2: format 1 (MT 0); the EP Mux IE has no length field (6.3.3).
	 * 6.2.3: one Data Transparent IE, so no length either (CVG Ext 00). */
	buf[0] = (uint8_t)((ONRP_CVG_EXT_NONE << 6) | ONRP_CVG_IE_EP_MUX);
	buf[1] = (uint8_t)(ep >> 8);
	buf[2] = (uint8_t)ep;
	buf[3] = (uint8_t)((ONRP_CVG_EXT_NONE << 6) | ONRP_CVG_IE_DATA_TRANSPARENT);
	if (len != 0) {
		memmove(&buf[ONRP_CVG_EP_OVERHEAD], payload, len);
	}
	return (int)n;
}

static bool has_offset(uint8_t si)
{
	return si == ONRP_CVG_SI_LAST || si == ONRP_CVG_SI_MIDDLE;
}

size_t onrp_cvg_data_ep_room(size_t cap, bool with_offset)
{
	size_t fixed = EP_SN_LEN + (with_offset ? OFF_LEN : 0U);
	size_t p8, p16;

	if (cap < 2U + fixed) {
		return 0;
	}
	/* With the 8-bit length the octets after it stop at 255. */
	p8 = cap - 2U - fixed;
	if (p8 > LEN8_MAX - fixed) {
		p8 = LEN8_MAX - fixed;
	}
	p16 = cap >= 3U + fixed ? cap - 3U - fixed : 0U;
	return p8 > p16 ? p8 : p16;
}

int onrp_cvg_data_ep_encode(uint16_t ep, uint8_t si, uint16_t sn, uint16_t offset,
			    const uint8_t *payload, size_t len, uint8_t *buf, size_t cap)
{
	size_t body = EP_SN_LEN + (has_offset(si) ? OFF_LEN : 0U) + len;
	bool len16 = body > LEN8_MAX;
	size_t n = (len16 ? 3U : 2U) + body;
	size_t i = 0;

	if ((payload == NULL && len != 0) || sn > ONRP_CVG_SN_MASK || si > ONRP_CVG_SI_MIDDLE ||
	    (!has_offset(si) && offset != 0) || body > 0xFFFFU) {
		return -EINVAL;
	}
	if (buf == NULL) {
		return (int)n;
	}
	if (cap < n) {
		return -ENOBUFS;
	}
	buf[i++] = (uint8_t)(((len16 ? ONRP_CVG_EXT_LEN16 : ONRP_CVG_EXT_LEN8) << 6) |
			     ONRP_CVG_IE_DATA_EP);
	if (len16) {
		buf[i++] = (uint8_t)(body >> 8);
	}
	buf[i++] = (uint8_t)body;
	buf[i++] = (uint8_t)(ep >> 8);
	buf[i++] = (uint8_t)ep;
	/* 6.2.7: SI, SLI 0 (no SDU length; TS 103 874-2 Table 9.3.4-1), SN. */
	buf[i++] = (uint8_t)((si << 6) | (sn >> 8));
	buf[i++] = (uint8_t)sn;
	if (has_offset(si)) {
		buf[i++] = (uint8_t)(offset >> 8);
		buf[i++] = (uint8_t)offset;
	}
	if (len != 0) {
		memmove(&buf[i], payload, len);
	}
	return (int)n;
}

const char *onrp_cvg_ep_name(uint16_t ep)
{
	switch (ep) {
	case ONRP_CVG_EP_APP:
		return "application";
	case ONRP_CVG_EP_ENVELOPE:
		return "OpenNR+ messages";
	case ONRP_CVG_EP_COJP:
		return "CoJP";
	case ONRP_CVG_EP_COJP_MGMT:
		return "CoJP management";
	case ONRP_CVG_EP_COJP_RELAY:
		return "CoJP relay";
	case ONRP_CVG_EP_IPV6:
		return "IPv6";
	case ONRP_CVG_EP_IPV6_HC:
		return "IPv6 HC";
	case ONRP_CVG_EP_CDD_REQ:
		return "CDD request";
	case ONRP_CVG_EP_CDD_RESP:
		return "CDD response";
	default:
		return "?";
	}
}
