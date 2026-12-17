// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * pingpong messages on air: building and parsing the common header (wire
 * format in pingpong_priv.h), the TX buffer, and the timing helpers every
 * role schedules with.
 */

#include <string.h>

#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include <onrp/phy.h>

#include "pingpong.h"
#include "pingpong_priv.h"

/* Packet buffer handed to the modem; one packet in flight at a time. */
uint8_t pp_tx_buf[PP_MAX_SIZE];

/* ---- Timing ------------------------------------------------------------------ */

/* The radio's scheduling limits in the current profile. */
static const struct onrp_phy_timing *pp_timing(void)
{
	const struct onrp_phy_caps *c = onrp_phy_caps(pp_phy);

	return c->timing_valid ? &c->timing[onrp_phy_profile(pp_phy)] : NULL;
}

uint64_t pingpong_lead_ticks(void)
{
	uint64_t t = ONRP_PHY_US_TO_TICKS(pp_cfg.lead_us);
	const struct onrp_phy_timing *tm = pp_timing();

	if (tm != NULL) {
		/* The same packet chain needs both paths. */
		uint64_t need = MAX(tm->lead[ONRP_PHY_OP_TX], tm->lead[ONRP_PHY_OP_RX]);

		t = MAX(t, need);
	}
	return t;
}

uint32_t pp_gap_ticks(void)
{
	const struct onrp_phy_timing *tm = pp_timing();

	return tm != NULL ? tm->gap : 0;
}

uint64_t pp_offset_ticks(void)
{
	return (uint64_t)pp_cfg.offset_slots * ONRP_PHY_SLOT_TICKS;
}

uint32_t pp_pkt_ticks(uint8_t mcs, uint16_t size)
{
	int n = onrp_phy_subslots_for(mcs, size);

	return n > 0 ? (uint32_t)n * ONRP_PHY_SUBSLOT_TICKS : 0;
}

/* ---- LBT --------------------------------------------------------------------- */

bool pp_lbt_on(void)
{
	return pp_cfg.lbt && onrp_phy_profile(pp_phy) != ONRP_PHY_PROFILE_STANDBY_NO_LBT;
}

/* RSSI_THRESHOLD_MAX = -52 dBm - max TX power (TS 103 636-4 cl. 7,
 * literal reading), kept within [-85, -52]. */
int8_t pp_lbt_threshold(void)
{
	int t = -52 - onrp_phy_tx_power_dbm(pp_cfg.tx_power);

	return (int8_t)CLAMP(t, -85, -52);
}

/* ---- Build / parse ------------------------------------------------------------- */

uint16_t pp_build(uint8_t type, uint16_t seq, uint16_t size, uint16_t min_size, int16_t rssi_2,
		  int16_t snr)
{
	size = CLAMP(size, MAX(min_size, PP_MSG_LEN), sizeof(pp_tx_buf));

	struct pp_msg m = {
		.magic = PP_MAGIC,
		.type = type,
		.seq = sys_cpu_to_le16(seq),
		.size = sys_cpu_to_le16(size),
		.rssi_2 = (int16_t)sys_cpu_to_le16((uint16_t)rssi_2),
		.snr = (int16_t)sys_cpu_to_le16((uint16_t)snr),
	};

	memcpy(pp_tx_buf, &m, sizeof(m));
	for (uint16_t i = PP_MSG_LEN; i < size; i++) {
		pp_tx_buf[i] = (uint8_t)i;
	}
	return size;
}

bool pp_parse(const struct onrp_phy_rx_info *rx, size_t min_len, struct pp_msg *m)
{
	if (rx->len < MAX(min_len, PP_MSG_LEN)) {
		return false;
	}
	memcpy(m, rx->data, sizeof(*m));
	if (m->magic != PP_MAGIC) {
		return false;
	}
	m->seq = sys_le16_to_cpu(m->seq);
	m->size = sys_le16_to_cpu(m->size);
	m->rssi_2 = (int16_t)sys_le16_to_cpu((uint16_t)m->rssi_2);
	m->snr = (int16_t)sys_le16_to_cpu((uint16_t)m->snr);
	return true;
}
