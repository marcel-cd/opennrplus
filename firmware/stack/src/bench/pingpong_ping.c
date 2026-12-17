// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * pingpong — the pinger: TX a ping at T, RX window around T + offset
 * where the pong lands (pingpong.h). The deviation of the pong's arrival
 * from T + offset measures the timing accuracy of the two radios.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/phy.h>

#include "pingpong.h"
#include "pingpong_priv.h"

LOG_MODULE_DECLARE(pingpong, CONFIG_ONRP_NODE_LOG_LEVEL);

/* First ping this far after "start", so the log line goes out first. */
#define PING_START_DELAY_MS 20

static struct {
	uint64_t t; /* modem time of the current ping */
	uint32_t seq;
	bool pong_seen;
} ping;

/* lock held */
static int ping_schedule(void)
{
	ping.seq++;
	ping.pong_seen = false;

	uint16_t len = pp_build(PP_PING, ping.seq, pp_cfg.size, 0, 0, 0);
	uint64_t guard = ONRP_PHY_US_TO_TICKS(pp_cfg.guard_us);

	const struct onrp_phy_tx tx = {
		.start_time = ping.t,
		.handle = PP_HANDLE(H_PING_TX, ping.seq),
		.receiver_id = pp_cfg.peer,
		.mcs = pp_cfg.mcs,
		.tx_power = pp_cfg.tx_power,
		.lbt_period = pp_lbt_on() ? ONRP_PHY_LBT_PERIOD_MIN : 0,
		.lbt_threshold_dbm = pp_lbt_threshold(),
		.data = pp_tx_buf,
		.len = len,
	};
	const struct onrp_phy_rx rx = {
		.start_time = ping.t + pp_offset_ticks() - guard,
		.handle = PP_HANDLE(H_PING_RX, ping.seq),
		.duration = pp_pkt_ticks(pp_cfg.mcs, len) + 2 * guard,
		.mode = ONRP_PHY_RX_SINGLE_SHOT,
		.receiver_filter = onrp_phy_short_id(pp_phy),
	};

	int err = onrp_phy_tx(pp_phy, &tx);

	if (err == 0) {
		pp_stats.sent++;
		err = onrp_phy_rx(pp_phy, &rx);
		if (err) {
			(void)onrp_phy_cancel(pp_phy, tx.handle);
		}
	}
	if (err) {
		pp_stats.last_err = err;
		LOG_WRN("ping %u: scheduling failed (%d)", ping.seq, err);
	}
	return err;
}

/* lock held; after the RX window of the current ping closed. */
static void ping_next(uint64_t now)
{
	if (!ping.pong_seen) {
		pp_stats.lost++;
		if (pp_cfg.verbose) {
			LOG_INF("ping %u: no pong", ping.seq);
		}
	}

	if (pp_count_limit != 0 && ping.seq >= pp_count_limit) {
		pp_finish();
		return;
	}

	ping.t += ONRP_PHY_MS_TO_TICKS(pp_cfg.interval_ms);

	uint64_t earliest = now + pingpong_lead_ticks();

	if (ping.t < earliest) {
		pp_stats.late++;
		ping.t = earliest;
	}
	if (ping_schedule() != 0) {
		pp_retry_later(pp_cfg.interval_ms);
	}
}

static void ping_on_rx(const struct onrp_phy_evt *evt)
{
	struct pp_msg m;

	if (H_KIND(evt->handle) != H_PING_RX || !pp_parse(&evt->rx, 0, &m) || m.type != PP_PONG ||
	    m.seq != (uint16_t)ping.seq) {
		return;
	}

	ping.pong_seen = true;
	pp_stats.received++;

	int32_t dev = (int32_t)((int64_t)(evt->rx.stf_time - ping.t) - (int64_t)pp_offset_ticks());

	pp_dev_add(dev);
	pp_stats.rssi_near_sum += evt->rx.rssi_2;
	pp_stats.rssi_far_sum += m.rssi_2;
	pp_stats.snr_near_sum += evt->rx.snr;
	pp_stats.snr_far_sum += m.snr;

	if (pp_cfg.verbose) {
		char rn[20], rf[20], sn[20], sf[20];

		LOG_INF("pong %u from 0x%04x: dev %d ticks (%d ns), RSSI %s/%s dBm, "
			"SNR %s/%s dB (here/there)",
			m.seq, evt->rx.plcf.transmitter_id, dev, pp_ticks_to_ns(dev),
			pp_fmt_q(rn, sizeof(rn), evt->rx.rssi_2, 2),
			pp_fmt_q(rf, sizeof(rf), m.rssi_2, 2), pp_fmt_q(sn, sizeof(sn), evt->rx.snr, 4),
			pp_fmt_q(sf, sizeof(sf), m.snr, 4));
	}
}

static void ping_on_done(const struct onrp_phy_evt *evt)
{
	switch (H_KIND(evt->handle)) {
	case H_PING_TX:
		if (evt->result != ONRP_PHY_OK) {
			pp_stats.tx_err++;
			pp_stats.last_err = evt->result;
			LOG_WRN("ping %u: TX %s", H_SEQ(evt->handle), onrp_phy_result_str(evt->result));
		}
		break;
	case H_PING_RX:
		if (H_SEQ(evt->handle) != (ping.seq & 0xFFFFFF)) {
			break;
		}
		if (evt->result != ONRP_PHY_OK) {
			pp_stats.last_err = evt->result;
			LOG_WRN("ping %u: RX %s", ping.seq, onrp_phy_result_str(evt->result));
		}
		ping_next(evt->time);
		break;
	default:
		break;
	}
}

/* lock held (PHY thread) */
void pp_ping_on_evt(const struct onrp_phy_evt *evt)
{
	if (evt->type == ONRP_PHY_EVT_RX) {
		ping_on_rx(evt);
	} else {
		ping_on_done(evt);
	}
}

/* lock held; restart the ping cycle after a scheduling failure. */
void pp_ping_retry(uint64_t now)
{
	ping.t = now + pingpong_lead_ticks();
	if (ping_schedule() != 0) {
		pp_retry_later(pp_cfg.interval_ms);
	}
}

/* lock held (tybus thread) */
int pp_ping_start(void)
{
	uint64_t now;
	int err;

	ping.seq = 0;

	err = onrp_phy_time_get(pp_phy, &now);
	if (err) {
		return err;
	}
	ping.t = now + pingpong_lead_ticks() + ONRP_PHY_MS_TO_TICKS(PING_START_DELAY_MS);
	LOG_INF("ping: every %u ms, pong after %u slots, %u B at MCS%u, %d dBm, to %s, "
		"lead %u us, %s%s",
		pp_cfg.interval_ms, pp_cfg.offset_slots, pp_cfg.size, pp_cfg.mcs,
		onrp_phy_tx_power_dbm(pp_cfg.tx_power),
		pp_cfg.peer == ONRP_PHY_SHORT_ID_BROADCAST ? "any" : "peer",
		(unsigned int)ONRP_PHY_TICKS_TO_US(pingpong_lead_ticks()),
		onrp_phy_profile_str(onrp_phy_profile(pp_phy)), pp_cfg.lbt ? ", LBT" : "");
	return ping_schedule();
}
