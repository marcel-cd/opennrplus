// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * pingpong statistics: the counters of a run, the summary logged at its
 * end, and the fixed-point formatting the logs use.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include <onrp/phy.h>

#include "pingpong.h"
#include "pingpong_priv.h"

LOG_MODULE_DECLARE(pingpong, CONFIG_ONRP_NODE_LOG_LEVEL);

/* ---- Counters (lock held) --------------------------------------------------- */

void pp_stats_clear(void)
{
	uint8_t r = pp_stats.role;

	memset(&pp_stats, 0, sizeof(pp_stats));
	pp_stats.role = r;
	pp_stats.dev_min = INT32_MAX;
	pp_stats.dev_max = INT32_MIN;
}

void pp_dev_add(int32_t dev)
{
	pp_stats.dev_min = MIN(pp_stats.dev_min, dev);
	pp_stats.dev_max = MAX(pp_stats.dev_max, dev);
	pp_stats.dev_sum += dev;
}

/* ---- Formatting --------------------------------------------------------------- */

/* "-45.50" from a value in 1/div units (div = 2 for RSSI, 4 for SNR). */
const char *pp_fmt_q(char *buf, size_t len, int32_t v, int div)
{
	int32_t a = v < 0 ? -v : v;

	snprintk(buf, len, "%s%d.%02d", v < 0 ? "-" : "", a / div, (a % div) * 100 / div);
	return buf;
}

/* "+39.62" ppm from parts per billion. */
const char *pp_fmt_ppm(char *buf, size_t len, int32_t ppb)
{
	int32_t a = ppb < 0 ? -ppb : ppb;

	snprintk(buf, len, "%s%d.%02d", ppb < 0 ? "-" : "+", a / 1000, (a % 1000) / 10);
	return buf;
}

int pp_ticks_to_ns(int32_t ticks)
{
	return (int)((int64_t)ticks * 1000000 / ONRP_PHY_TICKS_PER_MS);
}

/* ---- Summary (tybus thread, lock held) ------------------------------------------ */

void pp_log_summary(void)
{
	static const char *const dev_label[] = {
		[PINGPONG_PING] = "deviation",
		[PINGPONG_FT] = "correction",
		[PINGPONG_PT] = "correction",
	};
	enum pingpong_role r = (enum pingpong_role)pp_stats.role;
	char a[20], b[20];

	LOG_INF("sent %u, received %u, lost %u, tx errors %u, rx errors %u, late %u",
		pp_stats.sent, pp_stats.received, pp_stats.lost, pp_stats.tx_err, pp_stats.rx_err,
		pp_stats.late);
	if (pp_stats.received > 0 && pp_stats.dev_min != INT32_MAX && r < ARRAY_SIZE(dev_label) &&
	    dev_label[r] != NULL) {
		LOG_INF("%s min/avg/max %d/%d/%d ticks", dev_label[r], pp_stats.dev_min,
			(int)(pp_stats.dev_sum / (int64_t)pp_stats.received), pp_stats.dev_max);
	}
	if (r == PINGPONG_PT) {
		LOG_INF("drift %s ppm, resyncs %u",
			pp_stats.drift_valid ? pp_fmt_ppm(a, sizeof(a), pp_stats.drift_ppb) : "-",
			pp_stats.resyncs);
	}
	if (pp_stats.received > 0) {
		LOG_INF("avg RSSI %s dBm, SNR %s dB (measured here)",
			pp_fmt_q(a, sizeof(a), pp_stats.rssi_near_sum / (int32_t)pp_stats.received,
				 2),
			pp_fmt_q(b, sizeof(b), pp_stats.snr_near_sum / (int32_t)pp_stats.received,
				 4));
	}
}

/* ---- API ------------------------------------------------------------------------ */

void pingpong_stats_get(struct pingpong_stats *out)
{
	k_mutex_lock(&pp_lock, K_FOREVER);
	*out = pp_stats;
	k_mutex_unlock(&pp_lock);
}

void pingpong_stats_reset(void)
{
	k_mutex_lock(&pp_lock, K_FOREVER);
	pp_stats_clear();
	k_mutex_unlock(&pp_lock);
}
