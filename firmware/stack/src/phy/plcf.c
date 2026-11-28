// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Physical header codec (TS 103 636-4 6.2.1): struct onrp_phy_plcf <->
 * on-air octets. No modem access, so a simulated PHY (and unit tests on
 * native_sim) can reuse it.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include <onrp/phy.h>

/* Octet 0 of both types: Header Format (bits 0-2), Packet length type
 * (bit 3: 0 = subslots, 1 = slots), Packet length - 1 (bits 4-7).
 * Bit 0 is the MSB (4.6). */
static int pack_len(uint8_t subslots, uint8_t format, uint8_t *o0)
{
	if (subslots >= 1 && subslots <= 16) {
		*o0 = (uint8_t)((format << 5) | (subslots - 1));
		return 0;
	}
	/* μ = 1: a slot is 2 subslots. */
	if (subslots <= 32 && subslots % 2 == 0) {
		*o0 = (uint8_t)((format << 5) | BIT(4) | (subslots / 2 - 1));
		return 0;
	}
	return -EINVAL;
}

int onrp_phy_plcf_pack(const struct onrp_phy_plcf *h, uint8_t out[ONRP_PHY_PLCF_MAX_LEN])
{
	if (h == NULL || out == NULL || h->tx_power > 15) {
		return -EINVAL;
	}

	if (h->type == ONRP_PHY_PLCF_TYPE_1) {
		/* Table 6.2.1-1: format 000, 3-bit DF MCS, octet 4 bit 4
		 * reserved (0). */
		if (h->format != 0 || h->mcs > 7 || pack_len(h->subslots, 0, &out[0]) != 0) {
			return -EINVAL;
		}
		out[1] = h->short_network_id;
		out[2] = h->transmitter_id >> 8;
		out[3] = h->transmitter_id & 0xFF;
		out[4] = (uint8_t)((h->tx_power << 4) | h->mcs);
		return 5;
	}

	if (h->type != ONRP_PHY_PLCF_TYPE_2 || h->mcs > 15 || h->nss > 3 ||
	    h->fb.format > 15 || h->fb.info > 0xFFF) {
		return -EINVAL;
	}
	/* Only formats 000 and 001 are defined (Tables 6.2.1-2, -2a). */
	if (h->format != ONRP_PHY_FMT_HARQ && h->format != ONRP_PHY_FMT_NO_HARQ) {
		return -EINVAL;
	}
	if (h->format == ONRP_PHY_FMT_HARQ &&
	    (h->harq.process > 7 || h->harq.ndi > 1 || h->harq.rv > 3)) {
		return -EINVAL;
	}
	if (pack_len(h->subslots, h->format, &out[0]) != 0) {
		return -EINVAL;
	}

	out[1] = h->short_network_id;
	out[2] = h->transmitter_id >> 8;
	out[3] = h->transmitter_id & 0xFF;
	out[4] = (uint8_t)((h->tx_power << 4) | h->mcs);
	out[5] = h->receiver_id >> 8;
	out[6] = h->receiver_id & 0xFF;
	/* Octet 7: NSS (bits 0-1), then format 000: RV (2-3), NDI (4),
	 * HARQ process (5-7); format 001: reserved (0). */
	out[7] = (uint8_t)(h->nss << 6);
	if (h->format == ONRP_PHY_FMT_HARQ) {
		out[7] |= (uint8_t)((h->harq.rv << 4) | (h->harq.ndi << 3) | h->harq.process);
	}
	/* Octets 8-9: feedback format (4), feedback info (12), 6.2.2. */
	out[8] = (uint8_t)((h->fb.format << 4) | (h->fb.info >> 8));
	out[9] = h->fb.info & 0xFF;
	return 10;
}

int onrp_phy_plcf_unpack(uint8_t type, const uint8_t *in, struct onrp_phy_plcf *h)
{
	if (in == NULL || h == NULL ||
	    (type != ONRP_PHY_PLCF_TYPE_1 && type != ONRP_PHY_PLCF_TYPE_2)) {
		return -EINVAL;
	}

	memset(h, 0, sizeof(*h));

	uint8_t len = (in[0] & 0x0F) + 1;

	h->type = type;
	h->format = in[0] >> 5;
	h->subslots = (in[0] & BIT(4)) ? len * 2 : len;
	h->short_network_id = in[1];
	h->transmitter_id = (uint16_t)((in[2] << 8) | in[3]);
	h->tx_power = in[4] >> 4;

	if (type == ONRP_PHY_PLCF_TYPE_1) {
		h->mcs = in[4] & 0x07;
		h->receiver_id = ONRP_PHY_SHORT_ID_BROADCAST;
		return 0;
	}

	h->mcs = in[4] & 0x0F;
	h->receiver_id = (uint16_t)((in[5] << 8) | in[6]);
	h->nss = in[7] >> 6;
	if (h->format == ONRP_PHY_FMT_HARQ) {
		h->harq.rv = (in[7] >> 4) & 0x3;
		h->harq.ndi = (in[7] >> 3) & 0x1;
		h->harq.process = in[7] & 0x7;
	}
	h->fb.format = in[8] >> 4;
	h->fb.info = (uint16_t)(((in[8] & 0x0F) << 8) | in[9]);
	return 0;
}
