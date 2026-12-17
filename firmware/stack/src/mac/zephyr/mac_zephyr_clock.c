// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * now() for the MAC core on Zephyr. onrp_phy_time_get() is a blocking
 * modem call on the nrf91 (an IPC round trip), and the core asks for the
 * time on every timer expiry, event and schedule. So the shell maps the
 * kernel clock (k_uptime_ticks(), CONFIG_SYS_CLOCK_TICKS_PER_SEC: 32768
 * on the nRF91) onto the PHY clock:
 *
 *   anchor   s0 = k_uptime_ticks(), then p0 = onrp_phy_time_get(): the
 *            kernel tick is read *before* the call, so the mapping runs
 *            ahead of the PHY clock by the call's duration, not behind.
 *   now()    p0 + (k_uptime_ticks() - s0) × 69.12 MHz / tick rate
 *   refresh  a new anchor once the old one is ANCHOR_MAX_MS old; a PHY
 *            event reported later than the mapping says moves it forward
 *            to the event's time (never back).
 *
 * Error bound of now() - PHY clock, with q = one kernel tick (30.5 µs),
 * c = the time_get call (about 0.1 … 1 ms), d = the rate difference of
 * the two clocks over ANCHOR_MAX_MS (≤ ±60 ppm assumed: 32.768 kHz
 * crystal vs. the modem's; 60 µs):
 *
 *     -(q + d) ≤ now() - PHY clock ≤ c + q + d    (about -90 µs … +1.1 ms)
 *
 * The core schedules nothing closer than the radio's lead + the shell's
 * margin (2 ms, mac_zephyr_env.c) to now(), so the operations stay in
 * time; a refresh may step now() back by up to the bound (the core only
 * compares against it with that margin).
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/mac/zephyr.h>

#include "mac_zephyr_priv.h"

LOG_MODULE_DECLARE(onrp_mac, CONFIG_ONRP_MAC_LOG_LEVEL);

#define ANCHOR_MAX_MS 1000

/* Kernel ticks -> stack ticks (69.12 MHz), without overflow. */
static uint64_t sys_to_phy(int64_t d)
{
	const int64_t tps = CONFIG_SYS_CLOCK_TICKS_PER_SEC;
	const int64_t rate = (int64_t)ONRP_PHY_TICKS_PER_MS * 1000;

	if (d <= 0) {
		return 0;
	}
	return (uint64_t)((d / tps) * rate + ((d % tps) * rate) / tps);
}

static bool anchor(struct onrp_mac_zephyr_port *p)
{
	int64_t s0 = k_uptime_ticks();
	uint64_t p0;

	if (onrp_phy_time_get(p->env.phy, &p0) != 0) {
		return false;
	}
	p->clk_phy_t = p0;
	p->clk_sys_t = s0;
	p->clk_valid = true;
	return true;
}

uint64_t mac_zephyr_now(struct onrp_mac_zephyr_port *p)
{
	if (!p->clk_valid ||
	    k_uptime_ticks() - p->clk_sys_t > (int64_t)k_ms_to_ticks_ceil64(ANCHOR_MAX_MS)) {
		if (!anchor(p) && !p->clk_valid) {
			LOG_WRN("no radio time");
			return 0;
		}
	}
	return p->clk_phy_t + sys_to_phy(k_uptime_ticks() - p->clk_sys_t);
}

void mac_zephyr_clock_seen(struct onrp_mac_zephyr_port *p, uint64_t t)
{
	if (!p->clk_valid) {
		return;
	}

	int64_t s = k_uptime_ticks();

	if (t > p->clk_phy_t + sys_to_phy(s - p->clk_sys_t)) {
		p->clk_phy_t = t;
		p->clk_sys_t = s;
	}
}
