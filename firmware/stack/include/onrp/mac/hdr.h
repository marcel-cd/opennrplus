// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC Header Type and MAC common headers — TS 103 636-4 cl. 6.3.2,
 * 6.3.3; identities cl. 4.2.3. Conventions: onrp/mac.h.
 */

#ifndef ONRP_MAC_HDR_H_
#define ONRP_MAC_HDR_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Identities (cl. 4.2.3.2, 4.2.3.3). */
#define ONRP_MAC_LONG_ID_NONE       0x00000000U /* reserved / undefined */
#define ONRP_MAC_LONG_ID_BACKEND    0xFFFFFFFEU
#define ONRP_MAC_LONG_ID_BROADCAST  0xFFFFFFFFU
#define ONRP_MAC_SHORT_ID_NONE      0x0000U
#define ONRP_MAC_SHORT_ID_BROADCAST 0xFFFFU

#define ONRP_MAC_SN_MAX      0x0FFFU /* 12-bit MAC sequence number */
#define ONRP_MAC_CHANNEL_MAX 0x1FFFU /* 13-bit absolute carrier number (TS 103 636-2) */

/* MAC security field, Table 6.3.2-1 (11 reserved). */
enum onrp_mac_sec_mode {
	ONRP_MAC_SEC_NONE = 0,    /* security not used */
	ONRP_MAC_SEC_NO_IE = 1,   /* used, no Security Info IE; PSN = MAC SN */
	ONRP_MAC_SEC_WITH_IE = 2, /* used, a MAC Security Info IE is in the PDU */
};

/* MAC Header Type field, Table 6.3.2-2 (0100..1110 reserved). */
enum onrp_mac_hdr_type {
	ONRP_MAC_HDR_DATA = 0,
	ONRP_MAC_HDR_BEACON = 1,
	ONRP_MAC_HDR_UNICAST = 2,
	ONRP_MAC_HDR_RD_BROADCAST = 3,
	ONRP_MAC_HDR_ESCAPE = 15, /* recognised, never built */
};

/* MAC Header Type + MAC common header, flattened. Fields the header
 * type does not carry are ignored on TX and 0 on RX. */
struct onrp_mac_hdr {
	uint8_t sec;        /* enum onrp_mac_sec_mode */
	uint8_t type;       /* enum onrp_mac_hdr_type */
	bool reset;         /* DATA, Unicast, RD Broadcasting: Reset bit */
	bool dwa;           /* Unicast: data without association (Rel-2) */
	uint16_t sn;        /* DATA, Unicast, RD Broadcasting: 12-bit SN */
	uint32_t nid_msb24; /* Beacon: 24 MSB of the Network ID (≠ 0, cl. 4.2.3.1) */
	uint32_t rx_addr;   /* Unicast: receiver Long RD ID */
	uint32_t tx_addr;   /* Beacon, Unicast, RD Broadcasting: own Long RD ID */
};

/* Lengths with the MAC Header Type octet. */
#define ONRP_MAC_HDR_LEN_DATA         3U
#define ONRP_MAC_HDR_LEN_BEACON       8U
#define ONRP_MAC_HDR_LEN_UNICAST      11U
#define ONRP_MAC_HDR_LEN_RD_BROADCAST 7U

/* Header type octet + common header. Returns the octets written. */
int onrp_mac_hdr_encode(const struct onrp_mac_hdr *h, uint8_t *buf, size_t cap);
/* Returns the octets consumed. -EBADMSG: version ≠ 00, reserved
 * security / type code, reserved address; -ENOTSUP: escape type. */
int onrp_mac_hdr_decode(const uint8_t *buf, size_t len, struct onrp_mac_hdr *h);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_HDR_H_ */
