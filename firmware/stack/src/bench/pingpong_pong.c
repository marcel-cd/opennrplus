// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * pingpong — the ponger: listen; a ping's STF at S → TX the pong at
 * S + offset (pingpong.h), echoing the ping's size and MCS and carrying
 * its RSSI / SNR as measured here.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/phy.h>

#include "pingpong.h"
#include "pingpong_priv.h"

LOG_MODULE_DECLARE(pingpong, CONFIG_ONRP_NODE_LOG_LEVEL);

static struct {
	uint32_t arm_seq;
	bool pending; /* a ping arrived; answer when the RX operation ends */
	uint16_t from;
	uint16_t seq;
	uint16_t size;
	uint8_t mcs;
	uint64_t stf;
	int16_t rssi_2;
	int16_t snr;
} pong;

/* lock held. now = 0: ask the modem. */
static int pong_arm(uint64_t now)
{
	uint64_t start = 0;

	pong.pending = false;

	if (onrp_phy_profile(pp_phy) != ONRP_PHY_PROFILE_IMMEDIATE) {
		if (now == 0 && onrp_phy_time_get(pp_phy, &now) != 0) {
			return -EIO;
		}
		start = now + pingpong_lead_ticks();
	}

	const struct onrp_phy_rx rx = {
		.start_time = start,
		.handle = PP_HANDLE(H_PONG_RX, ++pong.arm_seq),
		.duration = PP_LISTEN_TICKS,
		.mode = ONRP_PHY_RX_SINGLE_SHOT,
		.receiver_filter = onrp_phy_short_id(pp_phy),
	};

	int err = onrp_phy_rx(pp_phy, &rx);

	if (err) {
		pp_stats.last_err = err;
		LOG_ERR("pong: arming RX failed (%d)", err);
	}
	return err;
}

/* lock held; the RX operation that caught a ping has ended. */
static void pong_send(uint64_t now)
{
	uint64_t target = pong.stf + pp_offset_ticks();

	if (target < now + pingpong_lead_ticks()) {
		pp_stats.late++;
		LOG_WRN("ping %u: too late to answer — raise the offset (pp set offset)",
			pong.seq);
		(void)pong_arm(now);
		return;
	}

	uint16_t len = pp_build(PP_PONG, pong.seq, pong.size, 0, pong.rssi_2, pong.snr);
	const struct onrp_phy_tx tx = {
		.start_time = target,
		.handle = PP_HANDLE(H_PONG_TX, pong.seq),
		.receiver_id = pong.from,
		.mcs = pong.mcs,
		.tx_power = pp_cfg.tx_power,
		.lbt_period = 0, /* answer in a slot the pinger reserved */
		.data = pp_tx_buf,
		.len = len,
	};

	int err = onrp_phy_tx(pp_phy, &tx);

	if (err) {
		pp_stats.tx_err++;
		pp_stats.last_err = err;
		(void)pong_arm(now);
		return;
	}
	pp_stats.sent++;
	pong.pending = false;
}

static void pong_on_rx(const struct onrp_phy_evt *evt)
{
	struct pp_msg m;

	if (H_KIND(evt->handle) != H_PONG_RX || !pp_parse(&evt->rx, 0, &m) || m.type != PP_PING) {
		return;
	}

	pp_stats.received++;
	pp_stats.rssi_near_sum += evt->rx.rssi_2;
	pp_stats.snr_near_sum += evt->rx.snr;

	pong.pending = true;
	pong.from = evt->rx.plcf.transmitter_id;
	pong.seq = m.seq;
	pong.size = m.size;
	pong.mcs = evt->rx.plcf.mcs;
	pong.stf = evt->rx.stf_time;
	pong.rssi_2 = evt->rx.rssi_2;
	pong.snr = evt->rx.snr;

	if (pp_cfg.verbose) {
		char r[20], s[20];

		LOG_INF("ping %u from 0x%04x: %u B, MCS%u, RSSI %s dBm, SNR %s dB", m.seq,
			pong.from, m.size, pong.mcs, pp_fmt_q(r, sizeof(r), evt->rx.rssi_2, 2),
			pp_fmt_q(s, sizeof(s), evt->rx.snr, 4));
	}
}

static void pong_on_done(const struct onrp_phy_evt *evt)
{
	switch (H_KIND(evt->handle)) {
	case H_PONG_RX:
		if (H_SEQ(evt->handle) != (pong.arm_seq & 0xFFFFFF)) {
			break;
		}
		if (pong.pending) {
			pong_send(evt->time);
		} else {
			(void)pong_arm(evt->time);
		}
		break;
	case H_PONG_TX:
		if (evt->result != ONRP_PHY_OK) {
			pp_stats.tx_err++;
			pp_stats.last_err = evt->result;
			LOG_WRN("pong %u: TX %s", H_SEQ(evt->handle), onrp_phy_result_str(evt->result));
		}
		(void)pong_arm(evt->time);
		break;
	default:
		break;
	}
}

/* lock held (PHY thread) */
void pp_pong_on_evt(const struct onrp_phy_evt *evt)
{
	if (evt->type == ONRP_PHY_EVT_RX) {
		pong_on_rx(evt);
	} else {
		pong_on_done(evt);
	}
}

/* lock held; re-arm after a scheduling failure. */
void pp_pong_retry(uint64_t now)
{
	if (pong_arm(now) != 0) {
		pp_retry_later(1000);
	}
}

/* lock held (tybus thread) */
int pp_pong_start(void)
{
	LOG_INF("pong: listening as 0x%04x, answering after %u slots, %s",
		onrp_phy_short_id(pp_phy), pp_cfg.offset_slots,
		onrp_phy_profile_str(onrp_phy_profile(pp_phy)));

	return pong_arm(0);
}
