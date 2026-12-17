// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Beacon mode, PT side: scan for two beacons (offset + drift), then only
 * wake for the uplink and its ACK window; every ACK's correction
 * re-anchors the PT's copy of the FT's grid (pingpong_anchor.c). Too many
 * uplinks without an ACK: back to scanning. The design is in
 * pingpong_sync.h.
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

/* The PT rescans after this many uplinks in a row without an ACK. */
#define PT_MAX_MISSES 3

struct pp_pt pp_pt;

/* lock held */
static int pt_scan_arm(uint64_t now)
{
	uint64_t start = 0;

	if (onrp_phy_profile(pp_phy) != ONRP_PHY_PROFILE_IMMEDIATE) {
		start = now + pingpong_lead_ticks();
	}

	const struct onrp_phy_rx rx = {
		.start_time = start,
		.handle = PP_HANDLE(H_PT_SCAN, ++pp_pt.scan_seq),
		.duration = PP_LISTEN_TICKS,
		.mode = ONRP_PHY_RX_SINGLE_SHOT,
		.receiver_filter = onrp_phy_short_id(pp_phy), /* broadcast passes too */
	};

	int err = onrp_phy_rx(pp_phy, &rx);

	if (err) {
		pp_stats.last_err = err;
		LOG_WRN("pt: arming scan failed (%d)", err);
	}
	return err;
}

/* lock held */
static void pt_rescan(uint64_t now)
{
	pp_pt.synced = false;
	pp_pt.beacons = 0;
	pp_pt.misses = 0;
	if (pt_scan_arm(now) != 0) {
		pp_retry_later(1000);
	}
}

/* lock held; schedule the next uplink and its ACK window. */
static int pt_schedule(uint64_t now)
{
	uint64_t earliest = now + pingpong_lead_ticks();
	uint32_t u;

	if (pp_pt.fresh) {
		u = pp_pt_first_slot(pp_pt_slot_at(earliest));
		pp_pt.fresh = false;
	} else {
		u = pp_pt.u + pp_pt.iv_slots;
	}
	while (pp_pt_local_time(u) < earliest) {
		u += pp_pt.iv_slots;
		pp_stats.late++;
	}

	pp_pt.u = u;
	pp_pt.t = pp_pt_local_time(u);
	pp_pt.seq++;
	pp_pt.ack_seen = false;

	uint16_t len = pp_build(PP_UPLINK, (uint16_t)pp_pt.seq, uplink_size(), UPLINK_LEN, 0, 0);

	sys_put_le32(u, &pp_tx_buf[PP_MSG_LEN]);

	uint64_t guard = ONRP_PHY_US_TO_TICKS(pp_cfg.guard_us);
	int64_t off = (int64_t)pp_offset_ticks();

	off += pp_pt_drift_scale(off);

	const struct onrp_phy_tx tx = {
		.start_time = pp_pt.t,
		.handle = PP_HANDLE(H_PT_UP, pp_pt.seq),
		.receiver_id = pp_pt.ft_id,
		.mcs = pp_cfg.mcs,
		.tx_power = pp_cfg.tx_power,
		.lbt_period = pp_lbt_on() ? ONRP_PHY_LBT_PERIOD_MIN : 0,
		.lbt_threshold_dbm = pp_lbt_threshold(),
		.data = pp_tx_buf,
		.len = len,
	};
	const struct onrp_phy_rx rx = {
		.start_time = pp_pt.t + (uint64_t)off - guard,
		.handle = PP_HANDLE(H_PT_ACK_RX, pp_pt.seq),
		.duration = pp_pkt_ticks(pp_cfg.mcs, ack_size()) + 2 * guard,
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
		LOG_WRN("uplink %u: scheduling failed (%d)", pp_pt.seq, err);
	}
	return err;
}

/* lock held; two beacons seen: start the uplinks. */
static void pt_synced(uint64_t now)
{
	char d[20];
	uint64_t want = ms_to_slots(pp_cfg.interval_ms);
	uint32_t k = (uint32_t)((want + pp_pt.bp_slots / 2) / pp_pt.bp_slots);

	pp_pt.iv_slots = MAX(k, 1U) * pp_pt.bp_slots;
	pp_pt.synced = true;
	pp_pt.fresh = true;
	pp_pt.misses = 0;

	uint32_t iv_ms = (uint32_t)((uint64_t)pp_pt.iv_slots * 10U / ONRP_PHY_SLOTS_PER_FRAME);

	LOG_INF("synced to FT 0x%04x: beacon every %u ms, uplink every %u ms%s, drift %s ppm",
		pp_pt.ft_id, (unsigned int)(pp_pt.bp_slots * 10U / ONRP_PHY_SLOTS_PER_FRAME),
		iv_ms,
		iv_ms != pp_cfg.interval_ms ? " (rounded to beacon periods)" : "",
		pp_fmt_ppm(d, sizeof(d), pp_pt.drift_ppb));

	if (pt_schedule(now) != 0) {
		pp_retry_later(1000);
	}
}

static void pt_on_rx(const struct onrp_phy_evt *evt)
{
	struct pp_msg m;

	switch (H_KIND(evt->handle)) {
	case H_PT_SCAN:
		if (pp_parse(&evt->rx, BEACON_LEN, &m) && m.type == PP_BEACON) {
			pp_pt_on_beacon(evt, &m);
		}
		break;
	case H_PT_ACK_RX:
		if (pp_parse(&evt->rx, ACK_LEN, &m) && m.type == PP_ACK) {
			pp_pt_on_ack(evt, &m);
		}
		break;
	default:
		break;
	}
}

/* lock held; the ACK window of the current uplink has closed. */
static void pt_after_ack_window(uint64_t now)
{
	if (!pp_pt.ack_seen) {
		pp_stats.lost++;
		pp_pt.misses++;
		if (pp_cfg.verbose) {
			LOG_INF("uplink %u: no ack", pp_pt.seq);
		}
		if (pp_pt.misses >= PT_MAX_MISSES) {
			LOG_WRN("sync lost after %u uplinks without ACK — scanning for beacons",
				pp_pt.misses);
			pp_stats.resyncs++;
			pt_rescan(now);
			return;
		}
	}

	if (pp_count_limit != 0 && pp_pt.seq >= pp_count_limit) {
		pp_finish();
		return;
	}
	if (pt_schedule(now) != 0) {
		pp_retry_later(1000);
	}
}

static void pt_on_done(const struct onrp_phy_evt *evt)
{
	switch (H_KIND(evt->handle)) {
	case H_PT_SCAN:
		if (H_SEQ(evt->handle) != (pp_pt.scan_seq & 0xFFFFFF) || pp_pt.synced) {
			break;
		}
		if (pp_pt.beacons >= 2) {
			pt_synced(evt->time);
		} else if (pt_scan_arm(evt->time) != 0) {
			pp_retry_later(1000);
		}
		break;
	case H_PT_UP:
		if (evt->result != ONRP_PHY_OK) {
			pp_stats.tx_err++;
			pp_stats.last_err = evt->result;
			LOG_WRN("uplink %u: TX %s", H_SEQ(evt->handle), onrp_phy_result_str(evt->result));
		}
		break;
	case H_PT_ACK_RX:
		if (H_SEQ(evt->handle) != (pp_pt.seq & 0xFFFFFF) || !pp_pt.synced) {
			break;
		}
		pt_after_ack_window(evt->time);
		break;
	default:
		break;
	}
}

void pp_pt_on_evt(const struct onrp_phy_evt *evt)
{
	if (evt->type == ONRP_PHY_EVT_RX) {
		pt_on_rx(evt);
	} else if (evt->type == ONRP_PHY_EVT_OP_DONE) {
		pt_on_done(evt);
	}
}

int pp_pt_start(void)
{
	uint64_t now = 0;

	memset(&pp_pt, 0, sizeof(pp_pt));

	if (onrp_phy_profile(pp_phy) != ONRP_PHY_PROFILE_IMMEDIATE) {
		int err = onrp_phy_time_get(pp_phy, &now);

		if (err) {
			return err;
		}
	}

	LOG_INF("pt: scanning for beacons as 0x%04x, then uplink every %u ms, %u B at MCS%u, "
		"%d dBm, ACK window ±%u us, %s%s",
		onrp_phy_short_id(pp_phy), pp_cfg.interval_ms, uplink_size(), pp_cfg.mcs,
		onrp_phy_tx_power_dbm(pp_cfg.tx_power), pp_cfg.guard_us,
		onrp_phy_profile_str(onrp_phy_profile(pp_phy)), pp_cfg.lbt ? ", LBT" : "");

	return pt_scan_arm(now);
}

void pp_pt_retry(uint64_t now)
{
	if (!pp_pt.synced) {
		pt_rescan(now);
	} else if (pt_schedule(now) != 0) {
		pp_retry_later(1000);
	}
}
