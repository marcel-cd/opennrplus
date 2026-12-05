// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core's Zephyr shell (CONFIG_ONRP_MAC_ZEPHYR): runs one
 * struct onrp_mac on Zephyr.
 *
 *  - PHY events: onrp_mac_zephyr_phy_evt() is the PHY callback; it
 *    feeds the core in the backend's event thread (nrf91: the PHY event
 *    thread, where radio-timed work belongs).
 *  - Timers: a delayable work item on a work queue (the system one by
 *    default), converted from stack time to kernel time.
 *  - now(): the PHY clock extrapolated from the kernel clock
 *    (mac_zephyr_clock.c): one onrp_phy_time_get() (nrf91: a blocking
 *    modem call) per second at most; error bound there.
 *  - random(): sys_rand, or PSA when there is no entropy driver.
 *  - Logs: the onrp_mac log module; indications: the callback below.
 *
 * Every input runs under one mutex, so the core sees one at a time.
 * Usage:
 *   onrp_mac_zephyr_init(&z, phy, &cfg);
 *   onrp_phy_init(phy, &phy_cfg, onrp_mac_zephyr_phy_evt, &z);
 *   onrp_mac_zephyr_start(&z);
 *
 * Below it, a port (struct onrp_mac_zephyr_port): the same for a MAC
 * instance the caller holds, under a mutex the caller gives — the node
 * runs its instances on ports, both under its one lock (plan 4.5n).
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

struct onrp_mac_zephyr;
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
 * RD ID and configuration; cfg's indicate and user are not used here. */
int onrp_mac_zephyr_port_init(struct onrp_mac_zephyr_port *p, struct onrp_mac *mac,
			      struct k_mutex *lock, struct onrp_phy *phy,
			      const struct onrp_mac_zephyr_cfg *cfg,
			      onrp_mac_zephyr_port_ind_cb_t indicate, void *user);
/* The PHY event callback of a port; register it with user = p. */
void onrp_mac_zephyr_port_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt,
				  void *user);

/* An indication of the core; runs with the shell's mutex held. */
typedef void (*onrp_mac_zephyr_ind_cb_t)(struct onrp_mac_zephyr *z,
					 const struct onrp_mac_ind *ind, void *user);

struct onrp_mac_zephyr_cfg {
	enum onrp_mac_role role;
	uint32_t long_id;                    /* own Long RD ID */
	const struct onrp_mac_cfg *mac_cfg;  /* NULL = the defaults */
	struct k_work_q *wq;                 /* timers; NULL = system work queue */
	onrp_mac_zephyr_ind_cb_t indicate;   /* may be NULL */
	void *user;
};

/* One MAC on Zephyr. Allocated by the caller; the fields are private. */
struct onrp_mac_zephyr {
	struct onrp_mac mac;
	struct k_mutex lock;
	struct onrp_mac_zephyr_port port;
	onrp_mac_zephyr_ind_cb_t indicate;
	void *user;
};

/* Set up the shell and its core for `phy` (not initialised yet). */
int onrp_mac_zephyr_init(struct onrp_mac_zephyr *z, struct onrp_phy *phy,
			 const struct onrp_mac_zephyr_cfg *cfg);

/* The PHY event callback; register it with user = z. */
void onrp_mac_zephyr_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user);

/* Upper-layer requests (onrp_mac_start() / _stop() / _config_set()). */
int onrp_mac_zephyr_start(struct onrp_mac_zephyr *z);
int onrp_mac_zephyr_stop(struct onrp_mac_zephyr *z);
int onrp_mac_zephyr_config_set(struct onrp_mac_zephyr *z, const struct onrp_mac_cfg *cfg);

/* While stopped: a new role, Long RD ID and configuration (NULL = the
 * defaults) for the next start (onrp_mac_init()). -EBUSY if running. */
int onrp_mac_zephyr_reset(struct onrp_mac_zephyr *z, enum onrp_mac_role role, uint32_t long_id,
			  const struct onrp_mac_cfg *cfg);
/* onrp_mac_status_get() under the lock. */
int onrp_mac_zephyr_status(struct onrp_mac_zephyr *z, struct onrp_mac_status *st);

/* The core instance with the shell's lock held, for the calls without a
 * wrapper here (onrp_mac_keys_set(), onrp_mac_pt_assoc_set(),
 * onrp_mac_ft_release(), onrp_mac_child_get(), …). Not from an
 * indication callback (the lock is held there already). Pair with
 * onrp_mac_zephyr_unlock(). */
struct onrp_mac *onrp_mac_zephyr_lock(struct onrp_mac_zephyr *z);
void onrp_mac_zephyr_unlock(struct onrp_mac_zephyr *z);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_ZEPHYR_H_ */
