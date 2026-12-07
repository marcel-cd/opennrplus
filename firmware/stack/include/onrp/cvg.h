// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ CVG PDU codec — ETSI TS 103 636-5 V2.2.1 cl. 6.3 (Release 2),
 * as built in 4.3c (doc/stack/dlc.org):
 *
 *   TX   service type 2, segmentation and reassembly (6.2.2.4, 6.2.7),
 *        with endpoint multiplexing (6.2.4.2): one Data EP IE (6.3.5)
 *        per CVG PDU — a complete SDU (SI 00) or a segment (SI 01 first,
 *        11 middle, 10 last, the last two with the Segmentation offset),
 *        the flow's 12-bit sequence number, SLI 0 (no SDU length), and a
 *        length field (CVG Ext 01 / 10) as the access profile
 *        TS 103 874-2 9.3.4 sets it. The transparent procedure (6.2.3:
 *        EP Mux IE + Data Transparent IE) is kept in the codec, OpenNR+
 *        does not send it. ARQ (service type 4, 6.2.10) on the flows
 *        the data service runs with it (rule Q1): the ARQ Feedback IE
 *        (6.3.9), format 1. No CVG security.
 *   RX   the IEs of header format 1 and 2 (6.3.2); the first SDU or
 *        segment of a CVG PDU and the endpoint it belongs to: a Data
 *        Transparent IE, a Data IE or a Data EP IE (6.3.4, 6.3.5).
 *
 * Plain C, no state. Conventions and errors as in <onrp/dlc.h>.
 */

#ifndef ONRP_CVG_H_
#define ONRP_CVG_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/cvg/ep.h>

#ifdef __cplusplus
extern "C" {
#endif

/* CVG Ext (Table 6.3.2-1): the length field after the header octet. */
enum onrp_cvg_ext {
	ONRP_CVG_EXT_NONE = 0,
	ONRP_CVG_EXT_LEN8 = 1,
	ONRP_CVG_EXT_LEN16 = 2,
};

/* CVG IE Type (Table 6.3.2-2). */
enum onrp_cvg_ie_type {
	ONRP_CVG_IE_EP_MUX = 0x00,
	ONRP_CVG_IE_DATA = 0x01,
	ONRP_CVG_IE_DATA_EP = 0x02,
	ONRP_CVG_IE_DATA_TRANSPARENT = 0x03,
	ONRP_CVG_IE_SECURITY = 0x04,
	ONRP_CVG_IE_TX_SERVICES_CFG = 0x05,
	ONRP_CVG_IE_ARQ_FEEDBACK = 0x06,
	ONRP_CVG_IE_ARQ_POLL = 0x07,
	ONRP_CVG_IE_FLOW_STATUS = 0x08,
	ONRP_CVG_IE_ESCAPE = 0x1E,
};

#define ONRP_CVG_EP_MUX_IE_LEN 3U /* header + Endpoint mux (16), fixed (6.3.3) */
/* What onrp_cvg_ep_encode() puts in front of the payload. */
#define ONRP_CVG_EP_OVERHEAD   (ONRP_CVG_EP_MUX_IE_LEN + 1U)
/* What onrp_cvg_data_ep_encode() puts in front of a complete SDU or a
 * first segment with an 8-bit length: header, length, Endpoint mux,
 * SI / SLI / Resv / Sequence number (6.3.5); 2 more with the
 * Segmentation offset, 1 more with a 16-bit length. */
#define ONRP_CVG_DATA_EP_OVERHEAD 6U
#define ONRP_CVG_SN_MASK          0x0FFFU /* 12-bit sequence number (6.3.4) */

/* Segmentation Indication (Table 6.3.4-1). */
enum onrp_cvg_si {
	ONRP_CVG_SI_COMPLETE = 0, /* a complete SDU */
	ONRP_CVG_SI_FIRST = 1,
	ONRP_CVG_SI_LAST = 2,
	ONRP_CVG_SI_MIDDLE = 3,
};

/* EP Mux IE + Data Transparent IE (header octets 0x00, ep, 0x03), then
 * the payload. Octets written (4 + len), -ENOBUFS, -EINVAL. */
int onrp_cvg_ep_encode(uint16_t ep, const uint8_t *payload, size_t len, uint8_t *buf,
		       size_t cap);
/* One Data EP IE with a length field (6.3.5; CVG Ext 01 while the octets
 * after the length fit 8 bits, else 10): Endpoint mux, SI, SLI 0, the
 * sequence number sn, for SI 10 / 11 the Segmentation offset, then the
 * payload (a complete SDU or the segment). Octets written, -ENOBUFS,
 * -EINVAL (sn past 12 bits, a reserved SI, an offset with SI 00 / 01). */
int onrp_cvg_data_ep_encode(uint16_t ep, uint8_t si, uint16_t sn, uint16_t offset,
			    const uint8_t *payload, size_t len, uint8_t *buf, size_t cap);
/* The largest payload a Data EP IE of `cap` octets in all carries, with
 * the Segmentation offset or without; 0 if not even its header fits. */
size_t onrp_cvg_data_ep_room(size_t cap, bool with_offset);

/* One IE of a received CVG PDU. */
struct onrp_cvg_ie {
	uint8_t type;        /* enum onrp_cvg_ie_type (format 2: from F2C) */
	bool mt;             /* header format 2 (Mux tag) */
	uint8_t mux_tag;
	const uint8_t *body; /* after the header (and length / type octets) */
	size_t len;
};

struct onrp_cvg_iter {
	const uint8_t *p;
	size_t len;
	size_t pos;
};

void onrp_cvg_iter_init(struct onrp_cvg_iter *it, const uint8_t *buf, size_t len);
/* The next IE: 1, 0 at the end, or a negative errno — -EBADMSG CVG Ext
 * 11 (6.3.2: "shall discard") or F2C 11, -EMSGSIZE a length past the
 * end, -ENOTSUP an IE without a length whose size the codec cannot
 * derive (it cannot be skipped). */
int onrp_cvg_ie_next(struct onrp_cvg_iter *it, struct onrp_cvg_ie *ie);

/* The SDU, or the segment of one, of a received CVG PDU. */
struct onrp_cvg_sdu {
	bool has_ep;           /* an endpoint applies (EP Mux IE or Data EP IE) */
	uint16_t ep;
	bool has_sn;           /* a Data IE / Data EP IE: service types 1-4 */
	uint16_t sn;           /* its sequence number (12 bits) */
	uint8_t si;            /* enum onrp_cvg_si (0 without has_sn) */
	uint16_t offset;       /* SI 10 / 11: the segment's first octet in the SDU */
	bool has_total;        /* SLI 1: the length of the full SDU */
	uint16_t total;
	uint8_t ie_type;       /* the IE that carried it */
	const uint8_t *data;   /* into the input */
	size_t len;
};

/* The first SDU (or segment) and its endpoint. 0, -ENOENT no data IE,
 * -ENOTSUP a Security IE before it (CVG security: not built), otherwise
 * as onrp_cvg_ie_next(). */
int onrp_cvg_decode(const uint8_t *buf, size_t len, struct onrp_cvg_sdu *out);

/* ---- ARQ (6.2.10, 6.3.9, 6.3.10; cvg_arq.c) ---------------------------------- */

/* Feedback info (Table 6.3.9-2), format 1. */
#define ONRP_CVG_FB_SDU   0U /* a complete SDU */
#define ONRP_CVG_FB_UP_TO 5U /* complete SDUs up to this one */

/* An ARQ Feedback IE's first element, or an ARQ Poll IE, and the endpoint
 * in front of it (6.2.4.2). */
struct onrp_cvg_arq {
	uint16_t ep;
	bool poll;   /* an ARQ Poll IE: sn the last SDU sent */
	bool nack;   /* A/N 1: not received */
	uint8_t info;
	uint16_t sn;
};

/* EP Mux IE + ARQ Feedback IE, format 1 without a length (CVG Ext 00):
 * ACK or NACK of the complete SDU sn. */
#define ONRP_CVG_ARQ_FB_LEN 6U
/* Octets written (6), -ENOBUFS, -EINVAL (sn past 12 bits). */
int onrp_cvg_arq_fb_encode(uint16_t ep, bool nack, uint16_t sn, uint8_t *buf, size_t cap);
/* EP Mux IE + ARQ Poll IE (6.3.10): "has the SDU sn arrived?" — the same
 * length and results. */
#define ONRP_CVG_ARQ_POLL_LEN ONRP_CVG_ARQ_FB_LEN
int onrp_cvg_arq_poll_encode(uint16_t ep, uint16_t sn, uint8_t *buf, size_t cap);
/* A CVG PDU that is ARQ signalling: 0 and *out; -ENOENT it is not (a
 * data IE first, or neither), -ENOTSUP feedback of another format
 * (segments, ranges: OpenNR+ acknowledges complete SDUs); else as
 * onrp_cvg_ie_next(). */
int onrp_cvg_arq_decode(const uint8_t *buf, size_t len, struct onrp_cvg_arq *out);

/* "application", "CoJP", …, or "?" for one OpenNR+ does not know. */
const char *onrp_cvg_ep_name(uint16_t ep);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_CVG_H_ */
