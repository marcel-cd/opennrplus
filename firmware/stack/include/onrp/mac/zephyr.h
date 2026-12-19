// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core on Zephyr (CONFIG_ONRP_MAC_ZEPHYR): a port runs one
 * struct onrp_mac the caller holds, under a mutex the caller gives — the
 * node runs its instances on ports, both under its one lock.
 *
 *  - PHY events: onrp_mac_zephyr_port_phy_evt() is the PHY callback; it
 *    feeds the core in the backend's event thread (nrf91: the PHY event
 *    thread, where radio-timed work belongs).
 *  - Timers: a delayable work item on a work queue (the system one by
 *    default), converted from stack time to kernel time.
 *  - now(): the PHY clock extrapolated from the kernel clock
 *    (mac_zephyr_clock.c): one onrp_phy_time_get() (nrf91: a blocking
 *    modem call) per second at most; error bound there.
 *  - random(): sys_rand, or PSA when there is no entropy driver.
 *  - Logs: the onrp_mac log module; indications: the port's callback.
 *
 * Every input runs under the mutex, so the core sees one at a time.
 */

#ifndef ONRP_MAC_ZEPHYR_H_
#define ONRP_MAC_ZEPHYR_H_

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/kernel.h>

#include <onrp/mac/core.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_mac_zephyr_port;
struct onrp_mac_zephyr_cfg;

/* An indication of a port's instance; runs with its mutex held. */
typedef void (*onrp_mac_zephyr_port_ind_cb_t)(struct onrp_mac_zephyr_port *p,
					      const struct onrp_mac_ind *ind, void *user);

/* One instance on Zephyr: its environment, timer and clock. Allocated by
 * the caller; the fields are private. */
struct onrp_mac_zephyr_port {
	struct onrp_mac *mac;
	struct k_mutex *lock;
	struct onrp_mac_env env;
	struct k_work_delayable timer;
	struct k_work_q *wq;
	bool timer_armed;
	onrp_mac_zephyr_port_ind_cb_t indicate;
	void *user;
	/* now(): PHY time `phy_t` was read at kernel tick `sys_t` or later. */
	bool clk_valid;
	uint64_t clk_phy_t;
	int64_t clk_sys_t;
};

/* Set up `mac` on `phy` (not initialised yet) with its inputs under
 * `lock`: the environment, then onrp_mac_init() with cfg's role, Long
 * RD ID and configuration. */
int onrp_mac_zephyr_port_init(struct onrp_mac_zephyr_port *p, struct onrp_mac *mac,
			      struct k_mutex *lock, struct onrp_phy *phy,
			      const struct onrp_mac_zephyr_cfg *cfg,
			      onrp_mac_zephyr_port_ind_cb_t indicate, void *user);
/* The PHY event callback of a port; register it with user = p. */
void onrp_mac_zephyr_port_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt,
				  void *user);

struct onrp_mac_zephyr_cfg {
	enum onrp_mac_role role;
	uint32_t long_id;                    /* own Long RD ID */
	const struct onrp_mac_cfg *mac_cfg;  /* NULL = the defaults */
	struct k_work_q *wq;                 /* timers; NULL = system work queue */
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_ZEPHYR_H_ */
