// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ CVG PDU codec — ETSI TS 103 636-5 V2.2.1 cl. 6.3 (Release 2),
 * as built in 4.3a (doc/stack/dlc.md):
 *
 *   TX   endpoint multiplexing (6.2.4.2) with one of
 *         - service type 1, sequence numbering (6.2.2.3, 6.2.7): one Data
 *           EP IE (6.3.5) for a complete SDU (SI 00, SLI 0) with the
 *           flow's 12-bit sequence number;
 *         - the transparent procedure (6.2.3): an EP Mux IE (6.3.3), then
 *           one Data Transparent IE (6.3.6).
 *        Neither has a length field: the one IE runs to the end of the CVG
 *        PDU, whose end the MAC SDU length gives (6.2.4.2 asks for a
 *        length only with more than one data IE). No segmentation, flow
 *        control, ARQ or security.
 *   RX   the IEs of header format 1 and 2 (6.3.2); the first SDU of a
 *        CVG PDU and the endpoint it belongs to: a Data Transparent IE, or
 *        a complete (SI 00) Data IE / Data EP IE (6.3.4, 6.3.5).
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
/* What onrp_cvg_data_ep_encode() puts in front: header, Endpoint mux,
 * SI / SLI / Resv / Sequence number (6.3.5). */
#define ONRP_CVG_DATA_EP_OVERHEAD 5U
#define ONRP_CVG_SN_MASK          0x0FFFU /* 12-bit sequence number (6.3.4) */

/* EP Mux IE + Data Transparent IE (header octets 0x00, ep, 0x03), then
 * the payload. Octets written (4 + len), -ENOBUFS, -EINVAL. */
int onrp_cvg_ep_encode(uint16_t ep, const uint8_t *payload, size_t len, uint8_t *buf,
		       size_t cap);
/* One Data EP IE, complete SDU with sequence number sn (octets 0x02, ep,
 * SI 00 | SLI 0 | Resv | SN), then the payload. Octets written (5 + len),
 * -ENOBUFS, -EINVAL. */
int onrp_cvg_data_ep_encode(uint16_t ep, uint16_t sn, const uint8_t *payload, size_t len,
			    uint8_t *buf, size_t cap);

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

/* The SDU of a received CVG PDU. */
struct onrp_cvg_sdu {
	bool has_ep;           /* an endpoint applies (EP Mux IE or Data EP IE) */
	uint16_t ep;
	bool has_sn;           /* a Data IE / Data EP IE: service types 1-4 */
	uint16_t sn;           /* its sequence number (12 bits) */
	uint8_t ie_type;       /* the IE that carried it */
	const uint8_t *data;   /* into the input */
	size_t len;
};

/* The first SDU and its endpoint. 0, -ENOENT no data IE, -ENOTSUP a
 * Security IE before it (CVG security: not built) or a segment,
 * otherwise as onrp_cvg_ie_next(). */
int onrp_cvg_decode(const uint8_t *buf, size_t len, struct onrp_cvg_sdu *out);

/* "application", "CoJP", …, or "?" for one OpenNR+ does not know. */
const char *onrp_cvg_ep_name(uint16_t ep);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_CVG_H_ */
