// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The 4.2c test PDU, built and read with the MAC PDU codec:
 *
 *   MAC Header Type   Beacon, no security          (cl. 6.3.2)
 *   Beacon header     Network ID MSB 24, own Long RD ID (cl. 6.3.3.2)
 *   OpenNR+ test IE   escape IE 111110 (proprietary, cl. 6.3.4):
 *                     sub-type ONRP_MAC_PROP_TEST, u32 seq, u32 frame
 *
 * Plain text: a beacon-type PDU goes unsecured or with a one-time HPC
 * (S1); 4.2c sends it unsecured.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac.h>

#include "core_priv.h"

static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static uint32_t get_be32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

int mac_test_pdu_build(uint8_t *buf, size_t cap, uint32_t network_id, uint32_t long_id,
		       uint32_t seq, uint32_t frame)
{
	/* TS 103 636-4 4.2.3.1: the 24 MSB of the Network ID go into the
	 * Beacon header, the 8 LSB into the physical header. */
	const struct onrp_mac_hdr h = {
		.sec = ONRP_MAC_SEC_NONE,
		.type = ONRP_MAC_HDR_BEACON,
		.nid_msb24 = network_id >> 8,
		.tx_addr = long_id,
	};
	uint8_t ie[ONRP_MAC_PROP_TEST_LEN];
	struct onrp_mac_pdu_builder b;
	int err;

	ie[0] = ONRP_MAC_PROP_TEST;
	put_be32(&ie[1], seq);
	put_be32(&ie[5], frame);

	err = onrp_mac_pdu_begin(&b, buf, cap, &h);
	if (err < 0) {
		return err;
	}
	err = onrp_mac_pdu_add_sdu(&b, ONRP_MAC_IE_ESCAPE, ie, sizeof(ie));
	if (err < 0) {
		return err;
	}
	return (int)onrp_mac_pdu_len(&b);
}

int mac_pdu_decode(const uint8_t *pdu, size_t len, struct onrp_mac_rx_pdu *out)
{
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	int err;

	memset(out, 0, sizeof(*out));
	/* Secured PDUs need the keys (onrp_sec_open(), 4.2e); not yet. */
	err = onrp_mac_pdu_parse(pdu, len, &out->hdr, &it);
	if (err < 0) {
		return err;
	}
	if (out->hdr.sec != ONRP_MAC_SEC_NONE) {
		return -ENOTSUP;
	}
	while ((err = onrp_mac_ie_next(&it, &ie)) > 0) {
		if (ie.type == ONRP_MAC_IE_ESCAPE && ie.len == ONRP_MAC_PROP_TEST_LEN &&
		    ie.payload[0] == ONRP_MAC_PROP_TEST) {
			out->test = true;
			out->test_seq = get_be32(&ie.payload[1]);
			out->test_frame = get_be32(&ie.payload[5]);
		}
	}
	return err < 0 ? err : 0;
}
