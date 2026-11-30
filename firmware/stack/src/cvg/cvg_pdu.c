// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG PDU codec (TS 103 636-5 6.3). See <onrp/cvg.h>.
 *
 *   header format 1 (6.3.2, Figures 6.3.2-1/-2): CVG Ext (bits 0-1) |
 *       MT = 0 (2) | CVG IE Type (3-7), then the 8 / 16-bit length
 *   header format 2 (Figures 6.3.2-3/-5): CVG Ext | MT = 1 | F2C (3-4) |
 *       Mux tag (5-7), then the length, then for F2C 10 an octet
 *       Reserved (0-2) | CVG IE Type (3-7)
 * The length covers "all octets starting from the octet following the
 * length field" (6.3.4), so for F2C 10 the type octet counts (impl.
 * reading: the clause states it for the Data IE only). An IE without a
 * length runs to the end of the CVG PDU unless its size is fixed (EP Mux
 * IE 2, Security IE 5 octets after the header).
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg.h>

#define F2C_DATA     0U
#define F2C_ARQ_FB   1U
#define F2C_IE_TYPE  2U
#define SECURITY_LEN 5U /* Resv | Key Index | Security IV Type, HPC (6.3.7) */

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

int onrp_cvg_data_ep_encode(uint16_t ep, uint16_t sn, const uint8_t *payload, size_t len,
			    uint8_t *buf, size_t cap)
{
	size_t n = ONRP_CVG_DATA_EP_OVERHEAD + len;

	if ((payload == NULL && len != 0) || sn > ONRP_CVG_SN_MASK) {
		return -EINVAL;
	}
	if (buf == NULL) {
		return (int)n;
	}
	if (cap < n) {
		return -ENOBUFS;
	}
	/* 6.3.5: format 1, CVG Ext 00 (one data IE, 6.2.4.2), Endpoint mux;
	 * 6.2.7: SI 00 (complete), SLI 0 (no SDU length), Resv 0, SN. */
	buf[0] = (uint8_t)((ONRP_CVG_EXT_NONE << 6) | ONRP_CVG_IE_DATA_EP);
	buf[1] = (uint8_t)(ep >> 8);
	buf[2] = (uint8_t)ep;
	buf[3] = (uint8_t)(sn >> 8);
	buf[4] = (uint8_t)sn;
	if (len != 0) {
		memmove(&buf[ONRP_CVG_DATA_EP_OVERHEAD], payload, len);
	}
	return (int)n;
}

void onrp_cvg_iter_init(struct onrp_cvg_iter *it, const uint8_t *buf, size_t len)
{
	*it = (struct onrp_cvg_iter){.p = buf, .len = buf != NULL ? len : 0};
}

/* The size of an IE without a length field: fixed, or the rest. */
static int unsized(uint8_t type, size_t rest, size_t *len)
{
	switch (type) {
	case ONRP_CVG_IE_EP_MUX:
		*len = 2;
		break;
	case ONRP_CVG_IE_SECURITY:
		*len = SECURITY_LEN;
		break;
	case ONRP_CVG_IE_DATA:
	case ONRP_CVG_IE_DATA_EP:
	case ONRP_CVG_IE_DATA_TRANSPARENT:
		*len = rest;
		return 0;
	default:
		return -ENOTSUP;
	}
	return *len <= rest ? 0 : -EMSGSIZE;
}

int onrp_cvg_ie_next(struct onrp_cvg_iter *it, struct onrp_cvg_ie *ie)
{
	const uint8_t *p = &it->p[it->pos];
	size_t rest = it->len - it->pos;
	size_t i = 1;
	size_t len = 0;
	bool has_len;

	if (rest == 0) {
		return 0;
	}

	uint8_t ext = p[0] >> 6;
	uint8_t f2c = (p[0] >> 3) & 0x3U;

	*ie = (struct onrp_cvg_ie){.mt = (p[0] & 0x20U) != 0, .type = p[0] & 0x1FU};
	if (ext == 3U || (ie->mt && f2c == 3U)) {
		return -EBADMSG;
	}
	has_len = ext != ONRP_CVG_EXT_NONE;
	if (has_len) {
		size_t l = ext == ONRP_CVG_EXT_LEN8 ? 1U : 2U;

		if (rest < 1U + l) {
			return -EMSGSIZE;
		}
		len = l == 1U ? p[1] : ((size_t)p[1] << 8) | p[2];
		i += l;
		if (len > rest - i) {
			return -EMSGSIZE;
		}
	}
	if (ie->mt) {
		ie->mux_tag = p[0] & 0x7U;
		if (f2c == F2C_IE_TYPE) {
			if (rest < i + 1U || (has_len && len == 0)) {
				return -EMSGSIZE;
			}
			ie->type = p[i++] & 0x1FU;
			len -= has_len ? 1U : 0U;
		} else {
			ie->type = f2c == F2C_DATA ? ONRP_CVG_IE_DATA : ONRP_CVG_IE_ARQ_FEEDBACK;
		}
	}
	if (!has_len) {
		int err = unsized(ie->type, rest - i, &len);

		if (err) {
			return err;
		}
	}
	ie->body = &p[i];
	ie->len = len;
	it->pos += i + len;
	return 1;
}

/* Data IE / Data EP IE after the Endpoint mux (6.3.4): SI (0-1) | SLI (2)
 * | Resv (3) | SN (12), [SDU length], [Segmentation offset], payload. */
static int data_ie(const uint8_t *b, size_t len, struct onrp_cvg_sdu *out)
{
	size_t i = 2;

	if (len < 2) {
		return -EMSGSIZE;
	}
	out->has_sn = true;
	out->sn = (uint16_t)(((b[0] & 0x0FU) << 8) | b[1]);
	if ((b[0] >> 6) != 0) {
		return -ENOTSUP; /* a segment: no reassembly in 4.3a */
	}
	i += (b[0] & 0x20U) ? 2U : 0U; /* SLI: the SDU length (redundant here) */
	if (len < i) {
		return -EMSGSIZE;
	}
	out->data = &b[i];
	out->len = len - i;
	return 0;
}

int onrp_cvg_decode(const uint8_t *buf, size_t len, struct onrp_cvg_sdu *out)
{
	struct onrp_cvg_iter it;
	struct onrp_cvg_ie ie;
	int r;

	*out = (struct onrp_cvg_sdu){0};
	onrp_cvg_iter_init(&it, buf, len);
	while ((r = onrp_cvg_ie_next(&it, &ie)) > 0) {
		switch (ie.type) {
		case ONRP_CVG_IE_EP_MUX:
			/* 6.2.4.2: it names the endpoint of the IEs after it. */
			out->has_ep = true;
			out->ep = (uint16_t)((ie.body[0] << 8) | ie.body[1]);
			break;
		case ONRP_CVG_IE_SECURITY:
			return -ENOTSUP; /* CVG security (6.2.13): not built */
		case ONRP_CVG_IE_DATA_TRANSPARENT:
			out->ie_type = ie.type;
			out->data = ie.body;
			out->len = ie.len;
			return 0;
		case ONRP_CVG_IE_DATA:
			out->ie_type = ie.type;
			return data_ie(ie.body, ie.len, out);
		case ONRP_CVG_IE_DATA_EP:
			if (ie.len < 2) {
				return -EMSGSIZE;
			}
			out->ie_type = ie.type;
			out->has_ep = true;
			out->ep = (uint16_t)((ie.body[0] << 8) | ie.body[1]);
			return data_ie(&ie.body[2], ie.len - 2U, out);
		default:
			break; /* ARQ, flow status, …: not used in 4.3a */
		}
	}
	return r < 0 ? r : -ENOENT;
}

const char *onrp_cvg_ep_name(uint16_t ep)
{
	switch (ep) {
	case ONRP_CVG_EP_APP:
		return "application";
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
