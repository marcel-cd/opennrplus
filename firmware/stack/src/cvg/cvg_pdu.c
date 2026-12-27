// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG PDU codec (TS 103 636-5 6.3), reception: the IEs of a CVG PDU and
 * its first SDU or segment. See <onrp/cvg.h>; the encoders: cvg_enc.c.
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

#include <onrp/cvg.h>

#define F2C_DATA     0U
#define F2C_ARQ_FB   1U
#define F2C_IE_TYPE  2U
#define SECURITY_LEN 5U /* Resv | Key Index | Security IV Type, HPC (6.3.7) */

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
	case ONRP_CVG_IE_ARQ_FEEDBACK: /* format 1 (6.3.9: "default format") */
	case ONRP_CVG_IE_ARQ_POLL:     /* 6.3.10 */
		*len = 2;
		break;
	case ONRP_CVG_IE_TX_SERVICES_CFG: /* 6.3.8 */
		*len = 4;
		break;
	case ONRP_CVG_IE_FLOW_STATUS: /* 6.3.11 */
		*len = 1;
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

/* Data IE / Data EP IE after the Endpoint mux (6.3.4, Figure 6.3.4-1):
 * SI (0-1) | SLI (2) | Resv (3) | SN (12), [SDU length (16): SLI 1],
 * [Segmentation offset (16): SI 10 / 11], payload. */
static int data_ie(const uint8_t *b, size_t len, struct onrp_cvg_sdu *out)
{
	size_t i = 2;

	if (len < 2) {
		return -EMSGSIZE;
	}
	out->has_sn = true;
	out->si = b[0] >> 6;
	out->sn = (uint16_t)(((b[0] & 0x0FU) << 8) | b[1]);
	out->has_total = (b[0] & 0x20U) != 0;
	if (out->has_total) {
		if (len < i + 2U) {
			return -EMSGSIZE;
		}
		out->total = (uint16_t)((b[i] << 8) | b[i + 1U]);
		i += 2U;
	}
	if (out->si == ONRP_CVG_SI_LAST || out->si == ONRP_CVG_SI_MIDDLE) {
		if (len < i + 2U) {
			return -EMSGSIZE;
		}
		out->offset = (uint16_t)((b[i] << 8) | b[i + 1U]);
		i += 2U;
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
			/* 6.2.4.2: it names the endpoint of the IEs after it. With
			 * a length field that leaves no room for the endpoint (6.3.3:
			 * 16 bits) it names none. */
			if (ie.len < 2U) {
				return -EMSGSIZE;
			}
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
			break; /* ARQ, flow status, …: not used */
		}
	}
	return r < 0 ? r : -ENOENT;
}
