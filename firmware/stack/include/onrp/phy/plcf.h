// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY: the physical header (PLCF), TS 103 636-4 6.2 — decoded
 * form, feedback helpers and the on-air codec (no modem access).
 * Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_PLCF_H_
#define ONRP_PHY_PLCF_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* PLCF type (6.2.1): type 1 = 40 bits (beacons, 5.2.3), type 2 = 80 bits
 * (everything else). The header format does not tell them apart, the
 * PHY does. */
#define ONRP_PHY_PLCF_TYPE_1      1U
#define ONRP_PHY_PLCF_TYPE_2      2U
#define ONRP_PHY_PLCF_MAX_LEN     10U /* octets, type 2 */

/* Header Format field of a type 2 PLCF (Tables 6.2.1-2 / 6.2.1-2a). */
#define ONRP_PHY_FMT_HARQ         0U /* 000: HARQ process fields, feedback requested */
#define ONRP_PHY_FMT_NO_HARQ      1U /* 001: no HARQ feedback for this DF */

/* Feedback format (Table 6.2.2-1). 8..14 are reserved. */
#define ONRP_PHY_FB_NONE          0U
#define ONRP_PHY_FB_FORMAT_1      1U /* HARQ proc · ACK · Buffer Status · CQI */
#define ONRP_PHY_FB_FORMAT_2      2U
#define ONRP_PHY_FB_FORMAT_3      3U
#define ONRP_PHY_FB_FORMAT_4      4U
#define ONRP_PHY_FB_FORMAT_5      5U
#define ONRP_PHY_FB_FORMAT_6      6U /* implicit NACK, retransmit with RV 0 */
#define ONRP_PHY_FB_FORMAT_7      7U
#define ONRP_PHY_FB_ESCAPE        15U

/* DF HARQ fields of a type 2 format 000 header (Table 6.2.1-2). */
struct onrp_phy_harq {
	uint8_t process; /* DF HARQ Process Number 0..7 */
	uint8_t ndi;     /* DF New Data Indication 0/1: toggles per new TB (5.5.1) */
	uint8_t rv;      /* DF Redundancy Version 0..3; order 0, 2, 3, 1 (5.5.1) */
};

/* Feedback carried in every type 2 header (6.2.2). */
struct onrp_phy_fb {
	uint8_t format; /* ONRP_PHY_FB_* */
	uint16_t info;  /* 12 bits, MSB first as in Tables 6.2.2-2a..g */
};

/* Feedback info, format 1 (Table 6.2.2-2a): HARQ process number (3),
 * transmission feedback (1: ACK = 1, NACK = 0), Buffer Status (4,
 * Table 6.2.2-4), CQI (4, Table 6.2.2-3). Format 6 (Table 6.2.2-2f)
 * has the process number and the low byte at the same places. */
static inline uint16_t onrp_phy_fb1_info(uint8_t process, bool ack, uint8_t buffer_status,
					  uint8_t cqi)
{
	return (uint16_t)(((process & 0x7U) << 9) | ((ack ? 1U : 0U) << 8) |
			  ((buffer_status & 0xFU) << 4) | (cqi & 0xFU));
}
#define ONRP_PHY_FB1_PROCESS(info) ((uint8_t)(((info) >> 9) & 0x7U))
#define ONRP_PHY_FB1_ACK(info)     ((bool)(((info) >> 8) & 0x1U))
#define ONRP_PHY_FB1_BS(info)      ((uint8_t)(((info) >> 4) & 0xFU))
#define ONRP_PHY_FB1_CQI(info)     ((uint8_t)((info) & 0xFU))

/* A decoded physical header (6.2.1). Fields a header type or format
 * does not carry are 0. */
struct onrp_phy_plcf {
	uint8_t type;             /* ONRP_PHY_PLCF_TYPE_1 / _2 */
	uint8_t format;           /* Header Format; type 2: ONRP_PHY_FMT_* (others reserved) */
	uint8_t short_network_id; /* 8 LSB of the Network ID (4.2.3.1) */
	uint8_t tx_power;         /* code, Table 6.2.1-3a; see onrp_phy_tx_power_dbm() */
	uint16_t transmitter_id;  /* Short RD ID of the transmitter */
	uint16_t receiver_id;     /* type 2 only; type 1: ONRP_PHY_SHORT_ID_BROADCAST */
	uint8_t mcs;              /* DF MCS */
	uint8_t subslots;         /* packet length in subslots (length type applied, μ = 1) */
	uint8_t nss;              /* Number of Spatial Streams code (Table 6.2.1-4): 0 = one */
	struct onrp_phy_harq harq; /* format 000 only */
	struct onrp_phy_fb fb;     /* type 2 only */
};

/* Physical header <-> on-air octets (TS 103 636-4 6.2.1): 5 octets for
 * type 1, 10 for type 2, MSB first. pack returns the octet count or
 * -EINVAL (field out of range, length not expressible); unpack takes the
 * type from the PHY (ONRP_PHY_PLCF_TYPE_*) and returns 0 or -EINVAL. */
int onrp_phy_plcf_pack(const struct onrp_phy_plcf *h, uint8_t out[ONRP_PHY_PLCF_MAX_LEN]);
int onrp_phy_plcf_unpack(uint8_t type, const uint8_t *in, struct onrp_phy_plcf *h);

struct onrp_phy_tx;

/* The physical header a TX request goes out with (TS 103 636-4 6.2.1),
 * from this radio's Network ID and Short RD ID. Every backend uses it.
 * 0, -EINVAL (field out of range) or -EMSGSIZE (payload too long). */
int onrp_phy_tx_plcf(const struct onrp_phy_tx *tx, uint32_t network_id, uint16_t short_id,
		     struct onrp_phy_plcf *h);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_PLCF_H_ */
