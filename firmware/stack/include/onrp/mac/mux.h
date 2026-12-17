// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC multiplexing header and IE framing — TS 103 636-4 cl. 6.3.4.
 * Conventions: onrp/mac.h.
 */

#ifndef ONRP_MAC_MUX_H_
#define ONRP_MAC_MUX_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* IE types. 0x00..0x3F: the 6-bit types of Table 6.3.4-2 (MAC_Ext
 * 00/01/10). Short IEs (MAC_Ext 11) map to 0x40 | type (no payload,
 * Table 6.3.4-3) and 0x60 | type (1-octet payload, Table 6.3.4-4), so a
 * short IE's header octet is 0x80 | value. Values not listed are
 * reserved. */
enum onrp_mac_ie_type {
	ONRP_MAC_IE_PADDING = 0x00,
	ONRP_MAC_IE_HLS_FLOW1 = 0x01, /* higher layer signalling */
	ONRP_MAC_IE_HLS_FLOW2 = 0x02,
	ONRP_MAC_IE_UP_FLOW1 = 0x03,  /* user plane data */
	ONRP_MAC_IE_UP_FLOW2 = 0x04,
	ONRP_MAC_IE_UP_FLOW3 = 0x05,
	ONRP_MAC_IE_UP_FLOW4 = 0x06,
	ONRP_MAC_IE_NETWORK_BEACON = 0x08,
	ONRP_MAC_IE_CLUSTER_BEACON = 0x09,
	ONRP_MAC_IE_ASSOC_REQ = 0x0A,
	ONRP_MAC_IE_ASSOC_RESP = 0x0B,
	ONRP_MAC_IE_ASSOC_RELEASE = 0x0C,
	ONRP_MAC_IE_RECONFIG_REQ = 0x0D,
	ONRP_MAC_IE_RECONFIG_RESP = 0x0E,
	ONRP_MAC_IE_ADDITIONAL_MSG = 0x0F,
	ONRP_MAC_IE_SEC_INFO = 0x10,
	ONRP_MAC_IE_ROUTE_INFO = 0x11,
	ONRP_MAC_IE_RES_ALLOC = 0x12,
	ONRP_MAC_IE_RACH = 0x13,       /* Random Access Resource IE */
	ONRP_MAC_IE_RD_CAP = 0x14,
	ONRP_MAC_IE_NEIGHBOURING = 0x15,
	ONRP_MAC_IE_BROADCAST_IND = 0x16,
	ONRP_MAC_IE_GROUP_ASSIGN = 0x17,
	ONRP_MAC_IE_LOAD_INFO = 0x18,
	ONRP_MAC_IE_MEAS_REPORT = 0x19,
	ONRP_MAC_IE_SOURCE_ROUTING = 0x1A,
	ONRP_MAC_IE_JOINING_BEACON = 0x1B,
	ONRP_MAC_IE_JOINING_INFO = 0x1C,
	ONRP_MAC_IE_ACCESS_TOKEN = 0x1D,
	ONRP_MAC_IE_ESCAPE = 0x3E,     /* proprietary; OpenNR+: time correction (T2) */
	ONRP_MAC_IE_TYPE_EXT = 0x3F,   /* option f: IE type extension octet */

	ONRP_MAC_IE_SHORT0_PADDING = 0x40,
	ONRP_MAC_IE_CONFIG_REQ = 0x41,
	ONRP_MAC_IE_KEEP_ALIVE = 0x42,
	ONRP_MAC_IE_SEC_INFO_SHORT = 0x50, /* MAC Security Info, payload length 0 */
	ONRP_MAC_IE_SHORT0_ESCAPE = 0x5E,

	ONRP_MAC_IE_SHORT1_PADDING = 0x60,
	ONRP_MAC_IE_RD_STATUS = 0x61,
	ONRP_MAC_IE_RD_CAP_SHORT = 0x62,
	ONRP_MAC_IE_ASSOC_CTRL = 0x63,
	ONRP_MAC_IE_APP_SEQ = 0x64,
	ONRP_MAC_IE_SHORT1_ESCAPE = 0x7E,  /* proprietary; OpenNR+: short time correction (T2) */
};

/* True for the types the tables define (not reserved). */
bool onrp_mac_ie_type_valid(uint8_t type);

/* One MAC mux header. len is the payload length (option f: without the
 * extension octet). For MAC_Ext 00 it is not on air; on RX it is 0. */
struct onrp_mac_mux {
	uint8_t mac_ext;  /* Table 6.3.4-1: 0 none, 1 8-bit, 2 16-bit length, 3 short IE */
	uint8_t type;     /* enum onrp_mac_ie_type */
	uint8_t ext_type; /* option f (type ONRP_MAC_IE_TYPE_EXT): IE type extension */
	uint16_t len;
};

int onrp_mac_mux_encode(const struct onrp_mac_mux *m, uint8_t *buf, size_t cap);
int onrp_mac_mux_decode(const uint8_t *buf, size_t len, struct onrp_mac_mux *m);

/* Padding IE of n octets in total (cl. 6.4.3.8, Tables 6.3.4-2..-4):
 * 1 → C0, 2 → E0 00, 3..257 → 40 (n−2) 00…, more → 80 (n−3) 00…. */
int onrp_mac_padding_encode(size_t n, uint8_t *buf, size_t cap);

/* One received IE; payload points into the PDU. */
struct onrp_mac_ie {
	uint8_t type;     /* enum onrp_mac_ie_type */
	uint8_t mac_ext;  /* as received */
	uint8_t ext_type; /* option f */
	const uint8_t *payload;
	uint16_t len;
};

struct onrp_mac_ie_iter {
	const uint8_t *buf;
	size_t len;
	size_t pos;
};

/* Iterate the IEs of buf from pos to len (len without the MIC). */
void onrp_mac_ie_iter_init(struct onrp_mac_ie_iter *it, const uint8_t *buf, size_t len,
			    size_t pos);
/* Next IE: 1 = *ie set, 0 = end, < 0 = the rest cannot be parsed (IEs
 * returned before stay valid). Padding and reserved types are skipped
 * by their length. MAC_Ext 00: the length comes from the IE's content
 * (impl., see mux.c). */
int onrp_mac_ie_next(struct onrp_mac_ie_iter *it, struct onrp_mac_ie *ie);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_MUX_H_ */
