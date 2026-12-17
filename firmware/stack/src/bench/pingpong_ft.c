// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Beacon mode, FT side: beacons on the slot grid, listening in between,
 * and an ACK for each uplink carrying its timing error (the correction).
 * The design is in pingpong_sync.h.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include <onrp/phy.h>

#include "pingpong.h"
#include "pingpong_priv.h"
#include "pingpong_sync.h"

LOG_MODULE_DECLARE(pingpong, CONFIG_ONRP_NODE_LOG_LEVEL);

/* Shortest listen window worth scheduling. */
#define FT_MIN_RX_TICKS ONRP_PHY_MS_TO_TICKS(1)
/* First beacon this far after "start", so the log line goes out first. */
#define FT_START_DELAY_MS 20

static struct {
	uint64_t t0;        /* FT modem time of slot 0 = beacon 0 */
	uint32_t bp_slots;  /* beacon period in slots */
	uint32_t beacon_no; /* last beacon scheduled */
	uint32_t rx_seq;
	/* uplink caught by the current RX operation, answered when it ends */
	bool pending;
	uint16_t from;
	uint16_t seq;
	uint32_t slot;
	int32_t corr;
	uint8_t mcs;
	uint64_t stf;
	int16_t rssi_2;
	int16_t snr;
} ft;

static uint64_t ft_beacon_time(uint32_t n)
{
	return ft.t0 + (uint64_t)n * ft.bp_slots * ONRP_PHY_SLOT_TICKS;
}

/* Operations between beacons must end by this time, so the next beacon
 * can still be scheduled after them. */
static uint64_t ft_window_end(void)
{
	return ft_beacon_time(ft.beacon_no + 1) - pingpong_lead_ticks() - FT_MARGIN_TICKS;
}

/* lock held */
static int ft_send_beacon(uint64_t now)
{
	uint64_t earliest = now + pingpong_lead_ticks();
	uint32_t n = ft.beacon_no + 1;

	while (ft_beacon_time(n) < earliest) {
		n++;
		pp_stats.late++;
	}
	ft.beacon_no = n;

	uint16_t len = pp_build(PP_BEACON, (uint16_t)n, BEACON_LEN, BEACON_LEN, 0, 0);

	sys_put_le32(n * ft.bp_slots, &pp_tx_buf[PP_MSG_LEN]);
	sys_put_le16(pp_cfg.beacon_ms, &pp_tx_buf[PP_MSG_LEN + 4]);

	const struct onrp_phy_tx tx = {
		.start_time = ft_beacon_time(n),
		.handle = PP_HANDLE(H_FT_BEACON, n),
		.receiver_id = ONRP_PHY_SHORT_ID_BROADCAST,
		.mcs = pp_cfg.mcs,
		.tx_power = pp_cfg.tx_power,
		.lbt_period = pp_lbt_on() ? ONRP_PHY_LBT_PERIOD_MIN : 0,
		.lbt_threshold_dbm = pp_lbt_threshold(),
		.data = pp_tx_buf,
		.len = len,
	};

	int err = onrp_phy_tx(pp_phy, &tx);

	if (err) {
		pp_stats.last_err = err;
		LOG_WRN("beacon %u: scheduling failed (%d)", n, err);
	}
	return err;
}

/* lock held; the previous operation has ended: listen until the next
 * beacon, or send it if there is no room left. */
static void ft_next(uint64_t now)
{
	uint64_t start = now + pingpong_lead_ticks();
	uint64_t end = ft_window_end();
	int err;

	ft.pending = false;

	if (end > start + FT_MIN_RX_TICKS) {
		const struct onrp_phy_rx rx = {
			.start_time = start,
			.handle = PP_HANDLE(H_FT_RX, ++ft.rx_seq),
			.duration = (uint32_t)MIN(end - start, (uint64_t)UINT32_MAX),
			.mode = ONRP_PHY_RX_SINGLE_SHOT,
			.receiver_filter = onrp_phy_short_id(pp_phy),
		};

		err = onrp_phy_rx(pp_phy, &rx);
		if (err) {
			pp_stats.last_err = err;
			LOG_WRN("ft: arming RX failed (%d)", err);
		}
	} else {
		err = ft_send_beacon(now);
	}
	if (err) {
		pp_retry_later(100);
	}
}

/* lock held; the RX operation that caught an uplink has ended. */
static void ft_send_ack(uint64_t now)
{
	uint64_t target = ft.stf + pp_offset_ticks();
	uint32_t dur = pp_pkt_ticks(ft.mcs, ack_size());

	if (target < now + pingpong_lead_ticks()) {
		pp_stats.late++;
		LOG_WRN("uplink %u: too late to answer — raise the offset (pp set offset)", ft.seq);
		ft_next(now);
		return;
	}
	if (target + dur > ft_window_end()) {
		pp_stats.late++;
		LOG_WRN("uplink %u: the ACK would collide with the next beacon", ft.seq);
		ft_next(now);
		return;
	}

	uint16_t len = pp_build(PP_ACK, ft.seq, ack_size(), ACK_LEN, ft.rssi_2, ft.snr);

	sys_put_le32(ft.slot, &pp_tx_buf[PP_MSG_LEN]);
	sys_put_le32((uint32_t)ft.corr, &pp_tx_buf[PP_MSG_LEN + 4]);

	const struct onrp_phy_tx tx = {
		.start_time = target,
		.handle = PP_HANDLE(H_FT_ACK, ft.seq),
		.receiver_id = ft.from,
		.mcs = ft.mcs,
		.tx_power = pp_cfg.tx_power,
		.lbt_period = 0, /* answer in the slot the uplink implies */
		.data = pp_tx_buf,
		.len = len,
	};

	int err = onrp_phy_tx(pp_phy, &tx);

	ft.pending = false;
	if (err) {
		pp_stats.tx_err++;
		pp_stats.last_err = err;
		ft_next(now);
		return;
	}
	pp_stats.sent++;
}

static void ft_on_rx(const struct onrp_phy_evt *evt)
{
	struct pp_msg m;

	if (H_KIND(evt->handle) != H_FT_RX || !pp_parse(&evt->rx, UPLINK_LEN, &m) ||
	    m.type != PP_UPLINK) {
		return;
	}

	uint32_t slot = sys_get_le32(&evt->rx.data[PP_MSG_LEN]);
	int64_t corr = (int64_t)(evt->rx.stf_time - (ft.t0 + (uint64_t)slot * ONRP_PHY_SLOT_TICKS));

	ft.pending = true;
	ft.from = evt->rx.plcf.transmitter_id;
	ft.seq = m.seq;
	ft.slot = slot;
	ft.corr = (int32_t)CLAMP(corr, INT32_MIN, INT32_MAX);
	ft.mcs = evt->rx.plcf.mcs;
	ft.stf = evt->rx.stf_time;
	ft.rssi_2 = evt->rx.rssi_2;
	ft.snr = evt->rx.snr;

	pp_stats.received++;
	pp_dev_add(ft.corr);
	pp_stats.rssi_near_sum += evt->rx.rssi_2;
	pp_stats.snr_near_sum += evt->rx.snr;

	if (pp_cfg.verbose) {
		char r[20], s[20];

		LOG_INF("uplink %u from 0x%04x: slot %u, error %d ticks (%d ns), RSSI %s dBm, "
			"SNR %s dB",
			m.seq, ft.from, slot, ft.corr, pp_ticks_to_ns(ft.corr),
			pp_fmt_q(r, sizeof(r), evt->rx.rssi_2, 2),
			pp_fmt_q(s, sizeof(s), evt->rx.snr, 4));
	}
}

static void ft_on_done(const struct onrp_phy_evt *evt)
{
	switch (H_KIND(evt->handle)) {
	case H_FT_BEACON:
		if (evt->result != ONRP_PHY_OK) {
			pp_stats.tx_err++;
			pp_stats.last_err = evt->result;
			LOG_WRN("beacon %u: TX %s", H_SEQ(evt->handle), onrp_phy_result_str(evt->result));
		}
		ft_next(evt->time);
		break;
	case H_FT_RX:
		if (H_SEQ(evt->handle) != (ft.rx_seq & 0xFFFFFF)) {
			break;
		}
		if (ft.pending) {
			ft_send_ack(evt->time);
		} else {
			ft_next(evt->time);
		}
		break;
	case H_FT_ACK:
		if (evt->result != ONRP_PHY_OK) {
			pp_stats.tx_err++;
			pp_stats.last_err = evt->result;
			LOG_WRN("ack %u: TX %s", H_SEQ(evt->handle), onrp_phy_result_str(evt->result));
		}
		ft_next(evt->time);
		break;
	default:
		break;
	}
}

void pp_ft_on_evt(const struct onrp_phy_evt *evt)
{
	if (evt->type == ONRP_PHY_EVT_RX) {
		ft_on_rx(evt);
	} else if (evt->type == ONRP_PHY_EVT_OP_DONE) {
		ft_on_done(evt);
	}
}

int pp_ft_start(void)
{
	uint64_t now;
	int err = onrp_phy_time_get(pp_phy, &now);

	if (err) {
		return err;
	}

	memset(&ft, 0, sizeof(ft));
	ft.bp_slots = ms_to_slots(pp_cfg.beacon_ms);
	ft.t0 = now + pingpong_lead_ticks() + ONRP_PHY_MS_TO_TICKS(FT_START_DELAY_MS);
	ft.beacon_no = UINT32_MAX; /* the first beacon is number 0 */

	LOG_INF("ft: beacon every %u ms as 0x%04x, ACK after %u slots, MCS%u, %d dBm, %s%s",
		pp_cfg.beacon_ms, onrp_phy_short_id(pp_phy), pp_cfg.offset_slots, pp_cfg.mcs,
		onrp_phy_tx_power_dbm(pp_cfg.tx_power),
		onrp_phy_profile_str(onrp_phy_profile(pp_phy)), pp_cfg.lbt ? ", LBT" : "");

	return ft_send_beacon(now);
}

void pp_ft_retry(uint64_t now)
{
	ft_next(now);
}
