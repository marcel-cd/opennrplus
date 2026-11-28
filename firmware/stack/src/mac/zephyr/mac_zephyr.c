// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core's Zephyr shell: the instance, the upper-layer requests,
 * PHY events and timer expiries into the core — every input under
 * z->lock. Overview in onrp/mac/zephyr.h.
 */

#include <errno.h>

#include <zephyr/kernel.h>

#include <onrp/mac/zephyr.h>

#include "mac_zephyr_priv.h"

/* System or application work queue. */
static void timer_handler(struct k_work *w)
{
	struct k_work_delayable *dw = k_work_delayable_from_work(w);
	struct onrp_mac_zephyr *z = CONTAINER_OF(dw, struct onrp_mac_zephyr, timer);

	k_mutex_lock(&z->lock, K_FOREVER);
	if (z->timer_armed) {
		z->timer_armed = false;
		onrp_mac_on_timer(&z->mac);
	}
	k_mutex_unlock(&z->lock);
}

int onrp_mac_zephyr_init(struct onrp_mac_zephyr *z, struct onrp_phy *phy,
			 const struct onrp_mac_zephyr_cfg *cfg)
{
	if (z == NULL || phy == NULL || cfg == NULL) {
		return -EINVAL;
	}

	k_mutex_init(&z->lock);
	k_work_init_delayable(&z->timer, timer_handler);
	z->wq = cfg->wq != NULL ? cfg->wq : &k_sys_work_q;
	z->timer_armed = false;
	z->indicate = cfg->indicate;
	z->user = cfg->user;
	z->clk_valid = false;
	mac_zephyr_env_fill(z, phy);
	return onrp_mac_init(&z->mac, &z->env, cfg->role, cfg->long_id, cfg->mac_cfg);
}

/* The backend's event thread. */
void onrp_mac_zephyr_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	struct onrp_mac_zephyr *z = user;

	if (z == NULL || phy != z->env.phy) {
		return;
	}
	k_mutex_lock(&z->lock, K_FOREVER);
	mac_zephyr_clock_seen(z, evt->time);
	onrp_mac_on_phy_evt(&z->mac, evt);
	k_mutex_unlock(&z->lock);
}

int onrp_mac_zephyr_start(struct onrp_mac_zephyr *z)
{
	k_mutex_lock(&z->lock, K_FOREVER);

	int err = onrp_mac_start(&z->mac);

	k_mutex_unlock(&z->lock);
	return err;
}

int onrp_mac_zephyr_stop(struct onrp_mac_zephyr *z)
{
	k_mutex_lock(&z->lock, K_FOREVER);

	int err = onrp_mac_stop(&z->mac);

	k_mutex_unlock(&z->lock);
	return err;
}

int onrp_mac_zephyr_config_set(struct onrp_mac_zephyr *z, const struct onrp_mac_cfg *cfg)
{
	k_mutex_lock(&z->lock, K_FOREVER);

	int err = onrp_mac_config_set(&z->mac, cfg);

	k_mutex_unlock(&z->lock);
	return err;
}

int onrp_mac_zephyr_reset(struct onrp_mac_zephyr *z, enum onrp_mac_role role, uint32_t long_id,
			  const struct onrp_mac_cfg *cfg)
{
	k_mutex_lock(&z->lock, K_FOREVER);

	int err = z->mac.running ? -EBUSY : onrp_mac_init(&z->mac, &z->env, role, long_id, cfg);

	k_mutex_unlock(&z->lock);
	return err;
}

int onrp_mac_zephyr_status(struct onrp_mac_zephyr *z, struct onrp_mac_status *st)
{
	k_mutex_lock(&z->lock, K_FOREVER);

	int err = onrp_mac_status_get(&z->mac, st);

	k_mutex_unlock(&z->lock);
	return err;
}

struct onrp_mac *onrp_mac_zephyr_lock(struct onrp_mac_zephyr *z)
{
	k_mutex_lock(&z->lock, K_FOREVER);
	return &z->mac;
}

void onrp_mac_zephyr_unlock(struct onrp_mac_zephyr *z)
{
	k_mutex_unlock(&z->lock);
}
