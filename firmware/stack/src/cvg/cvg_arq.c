// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG ARQ signalling (TS 103 636-5 V2.2.1 6.2.10): the ARQ Feedback IE
 * (6.3.9) in its format 1 — A/N (1) | Feedback info (3) | Sequence
 * number (12) — for a complete SDU (000) or all up to one (101), behind
 * the EP Mux IE of its flow (6.2.4.2, Figure 6.2.4.2-1); the ARQ Poll IE
 * (6.3.10) — Reserved (4) | Sequence number (12) — the same way. Formats
 * 2 to 4 (segments, ranges) are not sent and not taken: the data service
 * acknowledges complete SDUs.
 */

#include <errno.h>

#include <onrp/cvg.h>

int onrp_cvg_arq_fb_encode(uint16_t ep, bool nack, uint16_t sn, uint8_t *buf, size_t cap)
{
	if (sn > ONRP_CVG_SN_MASK) {
		return -EINVAL;
	}
	if (buf == NULL || cap < ONRP_CVG_ARQ_FB_LEN) {
		return -ENOBUFS;
	}
	/* Format 1 (MT 0), no length fields (CVG Ext 00): both IEs are fixed. */
	buf[0] = (uint8_t)((ONRP_CVG_EXT_NONE << 6) | ONRP_CVG_IE_EP_MUX);
	buf[1] = (uint8_t)(ep >> 8);
	buf[2] = (uint8_t)ep;
	buf[3] = (uint8_t)((ONRP_CVG_EXT_NONE << 6) | ONRP_CVG_IE_ARQ_FEEDBACK);
	buf[4] = (uint8_t)((nack ? 0x80U : 0U) | (ONRP_CVG_FB_SDU << 4) | (sn >> 8));
	buf[5] = (uint8_t)sn;
	return (int)ONRP_CVG_ARQ_FB_LEN;
}

int onrp_cvg_arq_poll_encode(uint16_t ep, uint16_t sn, uint8_t *buf, size_t cap)
{
	int n = onrp_cvg_arq_fb_encode(ep, false, sn, buf, cap);

	if (n > 0) {
		buf[3] = (uint8_t)((ONRP_CVG_EXT_NONE << 6) | ONRP_CVG_IE_ARQ_POLL);
		buf[4] = (uint8_t)(sn >> 8); /* its first four bits reserved */
	}
	return n;
}

int onrp_cvg_arq_decode(const uint8_t *buf, size_t len, struct onrp_cvg_arq *out)
{
	struct onrp_cvg_iter it;
	struct onrp_cvg_ie ie;
	bool has_ep = false;
	int r;

	*out = (struct onrp_cvg_arq){0};
	onrp_cvg_iter_init(&it, buf, len);
	while ((r = onrp_cvg_ie_next(&it, &ie)) > 0) {
		switch (ie.type) {
		case ONRP_CVG_IE_EP_MUX:
			if (ie.len < 2U) {
				return -EMSGSIZE;
			}
			out->ep = (uint16_t)(((uint16_t)ie.body[0] << 8) | ie.body[1]);
			has_ep = true;
			break;
		case ONRP_CVG_IE_ARQ_FEEDBACK:
		case ONRP_CVG_IE_ARQ_POLL:
			if (!has_ep || ie.len < 2U) {
				return -ENOENT; /* a Mux Tag flow, or none: not ours */
			}
			out->poll = ie.type == ONRP_CVG_IE_ARQ_POLL;
			out->nack = !out->poll && (ie.body[0] & 0x80U) != 0U;
			out->info = out->poll ? 0U : (ie.body[0] >> 4) & 0x7U;
			out->sn = (uint16_t)((((uint16_t)ie.body[0] & 0x0FU) << 8) | ie.body[1]);
			if (out->info != ONRP_CVG_FB_SDU && out->info != ONRP_CVG_FB_UP_TO) {
				return -ENOTSUP;
			}
			return 0;
		default:
			return -ENOENT; /* data (or something else) first */
		}
	}
	return r < 0 ? r : -ENOENT;
}
