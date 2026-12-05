// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A port of the MAC core's Zephyr shell: one instance the caller holds,
 * PHY events and timer expiries into it under the caller's mutex (the
 * node's one lock for both of a router's instances, plan 4.5n).
 * Overview in onrp/mac/zephyr.h.
 */

#include <errno.h>

#include <zephyr/kernel.h>

#include <onrp/mac/zephyr.h>

#include "mac_zephyr_priv.h"

/* System or application work queue. */
static void timer_handler(struct k_work *w)
{
	struct k_work_delayable *dw = k_work_delayable_from_work(w);
	struct onrp_mac_zephyr_port *p = CONTAINER_OF(dw, struct onrp_mac_zephyr_port, timer);

	k_mutex_lock(p->lock, K_FOREVER);
	if (p->timer_armed) {
		p->timer_armed = false;
		onrp_mac_on_timer(p->mac);
	}
	k_mutex_unlock(p->lock);
}

int onrp_mac_zephyr_port_init(struct onrp_mac_zephyr_port *p, struct onrp_mac *mac,
			      struct k_mutex *lock, struct onrp_phy *phy,
			      const struct onrp_mac_zephyr_cfg *cfg,
			      onrp_mac_zephyr_port_ind_cb_t indicate, void *user)
{
	if (p == NULL || mac == NULL || lock == NULL || phy == NULL || cfg == NULL) {
		return -EINVAL;
	}
	p->mac = mac;
	p->lock = lock;
	k_work_init_delayable(&p->timer, timer_handler);
	p->wq = cfg->wq != NULL ? cfg->wq : &k_sys_work_q;
	p->timer_armed = false;
	p->indicate = indicate;
	p->user = user;
	p->clk_valid = false;
	mac_zephyr_env_fill(p, phy);
	return onrp_mac_init(mac, &p->env, cfg->role, cfg->long_id, cfg->mac_cfg);
}

/* The backend's event thread. */
void onrp_mac_zephyr_port_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt,
				  void *user)
{
	struct onrp_mac_zephyr_port *p = user;

	if (p == NULL || phy != p->env.phy) {
		return;
	}
	k_mutex_lock(p->lock, K_FOREVER);
	mac_zephyr_clock_seen(p, evt->time);
	onrp_mac_on_phy_evt(p->mac, evt);
	k_mutex_unlock(p->lock);
}
