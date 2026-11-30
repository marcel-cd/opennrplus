// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ DLC PDU codec — ETSI TS 103 636-5 V2.2.1 cl. 5.3 (Release 2),
 * as built in 4.3a (doc/stack/dlc.md):
 *
 *   DLC header        service type 1 (5.3.3.1, the one OpenNR+ sends):
 *                     IE Type (4) | SI (2) | Sequence number (10), and
 *                     for the last / a middle segment the Segmentation
 *                     offset (16); service type 0 (5.3.2): IE Type (4) |
 *                     Reserved (4), received
 *   routing header    5.3.4, Figure 5.3.4-1: bitmap (2 octets), then the
 *                     addresses Dest_Add leaves in, Hop-count, Hop-limit,
 *                     Delay, Sequence number (routing type 101)
 *
 * Plain C, no state, no allocation. Conventions as in <onrp/mac.h>:
 * octets first octet first, bit 0 of an octet is its MSB (-5 cl. 4.4),
 * multi-octet fields big-endian. TX: reserved bits written 0, reserved
 * codes refused (-EINVAL). RX: reserved bits ignored; a reserved code the
 * layout depends on makes the PDU unusable (-EBADMSG). Encoders called
 * with buf == NULL return the length they need. Errors as in <onrp/mac.h>:
 * -EINVAL, -ENOBUFS (TX), -EMSGSIZE, -EBADMSG, -ENOTSUP (RX).
 */

#ifndef ONRP_DLC_H_
#define ONRP_DLC_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- DLC header (5.3.1 - 5.3.3) ----------------------------------------------------- */

/* DLC IE Type, the first 4 bits of every DLC PDU (Table 5.3.1-1). */
enum onrp_dlc_ie_type {
	ONRP_DLC_IE_DATA0_ROUTED = 0x0, /* service type 0 with a routing header */
	ONRP_DLC_IE_DATA0 = 0x1,        /* service type 0, the CVG PDU directly */
	ONRP_DLC_IE_DATA_ROUTED = 0x2,  /* service type 1, 2 or 3 with a routing header */
	ONRP_DLC_IE_DATA = 0x3,         /* service type 1, 2 or 3, the CVG PDU directly */
	ONRP_DLC_IE_TIMERS = 0x4,       /* DLC Timers configuration Control IE (5.3.3.2) */
	ONRP_DLC_IE_DATA0_EXT = 0x5,    /* service type 0, DLC Extension header follows */
	ONRP_DLC_IE_DATA_EXT = 0x6,     /* service type 1/2/3, DLC Extension header follows */
	ONRP_DLC_IE_ESCAPE = 0xE,
};

#define ONRP_DLC_HDR0_LEN 1U /* service type 0: one octet (4.3.1.2) */
#define ONRP_DLC_HDR1_LEN 2U /* types 1-3, complete SDU or first segment (5.2.4) */
#define ONRP_DLC_HDR1_SEG_LEN 4U /* ... last / middle segment, with the offset */
#define ONRP_DLC_SN_MASK  0x03FFU /* 10-bit sequence number (Figure 5.3.3.1-1) */

/* Segmentation Indication (Table 5.3.3.1-1). */
enum onrp_dlc_si {
	ONRP_DLC_SI_COMPLETE = 0, /* the complete SDU */
	ONRP_DLC_SI_FIRST = 1,
	ONRP_DLC_SI_LAST = 2,
	ONRP_DLC_SI_MIDDLE = 3,
};

/* A received DLC PDU. */
struct onrp_dlc_pdu {
	uint8_t ie_type;    /* enum onrp_dlc_ie_type */
	uint8_t service;    /* 0, or 1 for "1, 2 or 3" (the header does not tell which) */
	bool routed;        /* the DLC SDU starts with a routing header */
	uint8_t si;         /* service types 1-3: enum onrp_dlc_si */
	uint16_t sn;        /* service types 1-3: Sequence number (10 bits) */
	uint16_t offset;    /* the segment's first octet in the SDU (0 for SI 00 / 01) */
	const uint8_t *sdu; /* the DLC SDU or its segment: [routing header] CVG PDU;
			     * into the input */
	size_t sdu_len;
};

/* The service type 0 header (Figure 5.3.2-1) into buf[0]: IE Type 0000
 * (with a routing header) or 0001. Returns 1, or -ENOBUFS. */
int onrp_dlc_hdr0_encode(bool routed, uint8_t *buf, size_t cap);

/* The service type 1 header (Figures 5.3.3.1-1 / -2) for SI `si`, the
 * SDU's sequence number and, for the last / a middle segment, the
 * offset. Returns 2 or 4, -EINVAL, -ENOBUFS. */
int onrp_dlc_hdr1_encode(bool routed, uint8_t si, uint16_t sn, uint16_t offset, uint8_t *buf,
			 size_t cap);

/* Split a received DLC PDU into header and SDU (or segment). 0, or:
 * -EMSGSIZE shorter than its header; -ENOTSUP a valid type not handled
 * (Timers configuration IE, DLC Extension header, Escape); -EBADMSG a
 * reserved IE Type. */
int onrp_dlc_pdu_decode(const uint8_t *buf, size_t len, struct onrp_dlc_pdu *p);

/* ---- Routing header (5.3.4) ------------------------------------------------------- */

/* QoS (Table 5.3.4-1); the other codes are reserved. */
enum onrp_dlc_qos {
	ONRP_DLC_QOS_LOW = 0,        /* low priority data */
	ONRP_DLC_QOS_HIGH = 3,       /* high priority data */
	ONRP_DLC_QOS_SIGNALLING = 6, /* high priority signalling */
};

/* Hop-count / limit (Table 5.3.4-1). */
enum onrp_dlc_hops {
	ONRP_DLC_HOPS_NONE = 0,  /* neither field */
	ONRP_DLC_HOPS_COUNT = 1, /* Hop-count only */
	ONRP_DLC_HOPS_BOTH = 2,  /* Hop-count and Hop-limit */
};

/* Dest_Add (Table 5.3.4-1): which addresses travel. */
enum onrp_dlc_dest_add {
	ONRP_DLC_ADDR_BOTH = 0,              /* source and destination present */
	ONRP_DLC_ADDR_TO_BROADCAST = 1,      /* destination 0xFFFFFFFF, omitted */
	ONRP_DLC_ADDR_TO_BACKEND = 2,        /* destination 0xFFFFFFFE, omitted */
	ONRP_DLC_ADDR_FROM_BACKEND = 3,      /* source 0xFFFFFFFE, omitted */
	ONRP_DLC_ADDR_BACKEND_BROADCAST = 4, /* both omitted: 0xFFFFFFFE to 0xFFFFFFFF */
};

/* Routing type (Table 5.3.4-2). */
enum onrp_dlc_route_type {
	ONRP_DLC_ROUTE_UPLINK = 0,      /* hop by hop to the backend (5.2.8.2) */
	ONRP_DLC_ROUTE_DL_FLOOD = 3,    /* downlink flooding from the backend (5.2.8.3) */
	ONRP_DLC_ROUTE_SOURCE = 4,      /* Selective Source Routing (5.2.9) */
	ONRP_DLC_ROUTE_LOCAL_FLOOD = 5, /* hop-limited flooding RD to RD (5.2.8.4.1) */
};

struct onrp_dlc_route {
	uint8_t qos;       /* enum onrp_dlc_qos */
	uint8_t hops;      /* enum onrp_dlc_hops */
	uint8_t dest_add;  /* enum onrp_dlc_dest_add */
	uint8_t type;      /* enum onrp_dlc_route_type */
	bool has_delay;    /* the Delay field */
	/* Long RD IDs (TS 103 636-4 4.2.3.2). TX: the ones Dest_Add omits
	 * are not written; RX: they are filled in (backend / broadcast). */
	uint32_t src;
	uint32_t dst;
	uint8_t hop_count; /* hops > NONE */
	uint8_t hop_limit; /* hops == BOTH */
	uint32_t delay_us; /* has_delay: cumulative transfer delay, 1 µs */
	uint8_t seq;       /* routing type 101 only */
};

/* Octets the routing header takes, or -EINVAL (a reserved code). */
int onrp_dlc_route_len(const struct onrp_dlc_route *r);
/* Encode; octets written, -EINVAL, -ENOBUFS. */
int onrp_dlc_route_encode(const struct onrp_dlc_route *r, uint8_t *buf, size_t cap);
/* Decode; octets consumed (the CVG PDU follows), -EMSGSIZE, -EBADMSG
 * (a reserved Hop-count / limit, Dest_Add or routing type code). */
int onrp_dlc_route_decode(const uint8_t *buf, size_t len, struct onrp_dlc_route *r);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_DLC_H_ */
