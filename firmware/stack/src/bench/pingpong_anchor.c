// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Beacon mode, PT side: its copy of the FT's slot grid — an anchor (FT
 * slot u_a at local time t_a) and the drift (ppb, > 0: our clock runs
 * faster than the FT's). Two beacons give the first anchor and drift,
 * each ACK's correction moves the anchor onto the FT's grid and refines
 * the drift. The design is in pingpong_sync.h.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include <onrp/phy.h>

#include "pingpong.h"
#include "pingpong_priv.h"
#include "pingpong_sync.h"

LOG_MODULE_DECLARE(pingpong, CONFIG_ONRP_NODE_LOG_LEVEL);

/* Drift update: estimate += residual / DRIFT_GAIN_DIV (gain 1/2). The
 * first estimate (from two beacons) is taken in full. */
#define DRIFT_GAIN_DIV 2
/* Sanity limit for the drift estimate: 1000 ppm. */
#define DRIFT_MAX_PPB 1000000

#define SLOT_TICKS ((int64_t)ONRP_PHY_SLOT_TICKS)

int64_t pp_pt_drift_scale(int64_t ticks)
{
	return ticks * pp_pt.drift_ppb / 1000000000LL;
}

static void drift_set(int64_t ppb)
{
	pp_pt.drift_ppb = (int32_t)CLAMP(ppb, -DRIFT_MAX_PPB, DRIFT_MAX_PPB);
	pp_stats.drift_ppb = pp_pt.drift_ppb;
	pp_stats.drift_valid = true;
}

/* Local modem time at which the FT's slot u starts. */
uint64_t pp_pt_local_time(uint32_t u)
{
	int64_t d = (int64_t)(int32_t)(u - pp_pt.u_a) * SLOT_TICKS;

	return pp_pt.t_a + d + pp_pt_drift_scale(d);
}

/* First FT slot starting at or after local time t (approximate: only
 * used to find a feasible slot, which pp_pt_local_time() then checks). */
uint32_t pp_pt_slot_at(uint64_t t)
{
	if (t <= pp_pt.t_a) {
		return pp_pt.u_a;
	}
	int64_t d = (int64_t)(t - pp_pt.t_a);
	int64_t ft_ticks = d - pp_pt_drift_scale(d);

	return pp_pt.u_a + (uint32_t)((ft_ticks + SLOT_TICKS - 1) / SLOT_TICKS);
}

/* First uplink slot (bp/2 + k * iv) at or after u_min. */
uint32_t pp_pt_first_slot(uint32_t u_min)
{
	uint32_t base = pp_pt.bp_slots / 2;

	if (u_min <= base) {
		return base;
	}
	return base + (u_min - base + pp_pt.iv_slots - 1) / pp_pt.iv_slots * pp_pt.iv_slots;
}

void pp_pt_on_beacon(const struct onrp_phy_evt *evt, const struct pp_msg *m)
{
	ARG_UNUSED(m);

	uint32_t slot = sys_get_le32(&evt->rx.data[PP_MSG_LEN]);
	uint16_t period_ms = sys_get_le16(&evt->rx.data[PP_MSG_LEN + 4]);

	if (period_ms == 0 || period_ms % 10 != 0) {
		return;
	}

	uint32_t bp = ms_to_slots(period_ms);

	if (pp_pt.beacons == 0 || evt->rx.plcf.transmitter_id != pp_pt.ft_id ||
	    bp != pp_pt.bp_slots || (int32_t)(slot - pp_pt.u_a) <= 0) {
		/* First beacon (or a different FT / period): offset only. */
		pp_pt.ft_id = evt->rx.plcf.transmitter_id;
		pp_pt.bp_slots = bp;
		pp_pt.u_a = slot;
		pp_pt.t_a = evt->rx.stf_time;
		pp_pt.anchor_from_ack = false;
		pp_pt.beacons = 1;
		LOG_INF("pt: beacon from 0x%04x (every %u ms), waiting for the next one",
			pp_pt.ft_id, period_ms);
		return;
	}

	/* Second beacon: both STFs carry the same chain delay, so their
	 * distance gives the drift cleanly. */
	int64_t d_local = (int64_t)(evt->rx.stf_time - pp_pt.t_a);
	int64_t d_ft = (int64_t)(slot - pp_pt.u_a) * SLOT_TICKS;

	drift_set((d_local - d_ft) * 1000000000LL / d_ft);
	pp_pt.u_a = slot;
	pp_pt.t_a = evt->rx.stf_time;
	pp_pt.anchor_from_ack = false;
	pp_pt.beacons = 2;
}

void pp_pt_on_ack(const struct onrp_phy_evt *evt, const struct pp_msg *m)
{
	uint32_t slot = sys_get_le32(&evt->rx.data[PP_MSG_LEN]);
	int32_t corr = (int32_t)sys_get_le32(&evt->rx.data[PP_MSG_LEN + 4]);

	if (m->seq != (uint16_t)pp_pt.seq || slot != pp_pt.u) {
		return;
	}

	pp_pt.ack_seen = true;
	pp_pt.misses = 0;

	/* The FT's slot u started `corr` earlier than we thought (FT ticks;
	 * the drift's effect on corr itself is far below a tick). */
	uint64_t grid = (uint64_t)((int64_t)pp_pt.t - corr);

	if (pp_pt.anchor_from_ack) {
		/* Residual rate since the last ACK anchor. Not after a beacon
		 * anchor: that one is off by the chain delay, which is not
		 * drift. */
		int64_t e = (int64_t)(int32_t)(pp_pt.u - pp_pt.u_a) * SLOT_TICKS;

		if (e > 0) {
			int64_t residual = -(int64_t)corr * 1000000000LL / e;

			drift_set(pp_pt.drift_ppb + residual / DRIFT_GAIN_DIV);
		}
	}
	pp_pt.u_a = pp_pt.u;
	pp_pt.t_a = grid;
	pp_pt.anchor_from_ack = true;

	pp_stats.received++;
	pp_dev_add(corr);
	pp_stats.rssi_near_sum += evt->rx.rssi_2;
	pp_stats.rssi_far_sum += m->rssi_2;
	pp_stats.snr_near_sum += evt->rx.snr;
	pp_stats.snr_far_sum += m->snr;

	if (pp_cfg.verbose) {
		char d[20], rn[20], rf[20], sn[20], sf[20];

		LOG_INF("ack %u: error %d ticks (%d ns), drift %s ppm, RSSI %s/%s dBm, "
			"SNR %s/%s dB (here/there)",
			m->seq, corr, pp_ticks_to_ns(corr),
			pp_fmt_ppm(d, sizeof(d), pp_pt.drift_ppb),
			pp_fmt_q(rn, sizeof(rn), evt->rx.rssi_2, 2),
			pp_fmt_q(rf, sizeof(rf), m->rssi_2, 2), pp_fmt_q(sn, sizeof(sn), evt->rx.snr, 4),
			pp_fmt_q(sf, sizeof(sf), m->snr, 4));
	}
}
