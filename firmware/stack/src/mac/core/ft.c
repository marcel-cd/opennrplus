// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT role (4.2c skeleton): the frame grid and the test
 * broadcast. The FT picks the grid's phase itself (TS 103 636-4 leaves
 * FT timing to the FT; impl.: one frame after the earliest TX). A test
 * PDU goes out at the start of every Cluster Beacon period's frame —
 * where the Cluster Beacon will go in 4.2d (slot 0, no Frame Offset,
 * cl. 6.4.2.3) — with PLCF type 1 as for beacons (cl. 5.2.3).
 */

#include <onrp/mac/core.h>

#include "core_priv.h"

static uint64_t frame_time(const struct onrp_mac *mac, uint32_t n)
{
	return mac->ft.frame0 + (uint64_t)n * ONRP_PHY_FRAME_TICKS;
}

/* Wake up early enough to schedule the TX of mac->ft.frame: the radio's
 * lead plus the shell's margin twice (the timer may fire late, the TX
 * call itself takes time). */
static void ft_arm(struct onrp_mac *mac)
{
	uint64_t t = frame_time(mac, mac->ft.frame);
	uint64_t ahead = mac_earliest(mac, 0, ONRP_PHY_OP_TX) + mac->env->margin;

	mac->env->timer_start(mac->env->ctx, t > ahead ? t - ahead : 0);
}

static void ft_send(struct onrp_mac *mac)
{
	struct onrp_phy *phy = mac->env->phy;
	uint32_t seq = mac->ft.seq + 1;
	int len = mac_test_pdu_build(mac->ft.buf, sizeof(mac->ft.buf), onrp_phy_network_id(phy),
				     mac->long_id, seq, mac->ft.frame);

	if (len < 0) {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_ERR, "test PDU %u: build failed (%d)", (unsigned int)seq,
			len);
		return;
	}

	const struct onrp_phy_tx tx = {
		.start_time = frame_time(mac, mac->ft.frame),
		.handle = MAC_HANDLE(mac, MAC_H_FT_TX, seq),
		.carrier = mac->par.carrier,
		.mcs = mac->par.mcs,
		.tx_power = mac->par.tx_power_code,
		/* Beacon-type broadcast: PLCF type 1 (cl. 5.2.3, 6.2.1). */
		.hdr = ONRP_PHY_HDR_T1,
		.data = mac->ft.buf,
		.len = (uint16_t)len,
	};
	int err = onrp_phy_tx(phy, &tx);

	if (err) {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "test PDU %u: scheduling failed (%d)",
			(unsigned int)seq, err);
		return;
	}
	mac->ft.seq = seq;
	mac->ft.tx_busy = true;
	mac->ft.tx_time = tx.start_time;
}

void mac_ft_start(struct onrp_mac *mac, uint64_t now)
{
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);

	mac->ft.frame0 = mac_earliest(mac, now, ONRP_PHY_OP_TX) + mac->env->margin +
			 ONRP_PHY_FRAME_TICKS;
	mac->ft.frame = 0;
	mac->ft.seq = 0;
	mac->ft.tx_busy = false;
	/* TS 103 636-4 5.5.1: HARQ feedback is timed in the receiver's
	 * subslot grid; the FT's grid starts at its frame 0. */
	(void)onrp_phy_harq_timing_set(mac->env->phy, mac->ft.frame0, c->harq_delay);

	mac_log(mac, ONRP_MAC_LOG_INF,
		"FT 0x%08x (short 0x%04x): test broadcast every %u frames, MCS%u, code %u",
		(unsigned int)mac->long_id, onrp_phy_short_id(mac->env->phy),
		(unsigned int)mac->par.cluster_period_frames, mac->par.mcs,
		mac->par.tx_power_code);
	ft_arm(mac);
}

void mac_ft_on_timer(struct onrp_mac *mac)
{
	uint64_t now = mac->env->now(mac->env->ctx);
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_TX);
	uint32_t every = mac->par.cluster_period_frames;

	/* Ran late: skip to the next period the radio can still make. */
	while (frame_time(mac, mac->ft.frame) < earliest) {
		mac->ft.frame += every;
		mac->stats.late++;
	}
	if (mac->ft.tx_busy) {
		/* The previous one has not reported yet; its buffer is still
		 * in use. */
		mac->stats.late++;
	} else {
		ft_send(mac);
	}
	mac->ft.frame += every;
	ft_arm(mac);
}

void mac_ft_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	if (evt->type != ONRP_PHY_EVT_OP_DONE || MAC_H_KIND(evt->handle) != MAC_H_FT_TX) {
		return;
	}

	struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_TX_DONE,
		.tx = {
			.seq = MAC_H_SEQ(evt->handle),
			.start_time = mac->ft.tx_time,
			.result = evt->result,
		},
	};

	mac->ft.tx_busy = false;
	if (evt->result == ONRP_PHY_OK) {
		mac->stats.tx++;
	} else {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "test PDU %u: TX %s", (unsigned int)ind.tx.seq,
			onrp_phy_result_str(evt->result));
	}
	mac_indicate(mac, &ind);
}
