// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core's Zephyr shell: one instance with its own mutex, on a port
 * (mac_zephyr_port.c); the upper-layer requests under that mutex.
 * Overview in onrp/mac/zephyr.h.
 */

#include <errno.h>

#include <zephyr/kernel.h>

#include <onrp/mac/zephyr.h>

#include "mac_zephyr_priv.h"

static void indicate(struct onrp_mac_zephyr_port *p, const struct onrp_mac_ind *ind, void *user)
{
	struct onrp_mac_zephyr *z = user;

	ARG_UNUSED(p);
	if (z->indicate != NULL) {
		z->indicate(z, ind, z->user);
	}
}

int onrp_mac_zephyr_init(struct onrp_mac_zephyr *z, struct onrp_phy *phy,
			 const struct onrp_mac_zephyr_cfg *cfg)
{
	if (z == NULL || phy == NULL || cfg == NULL) {
		return -EINVAL;
	}
	k_mutex_init(&z->lock);
	z->indicate = cfg->indicate;
	z->user = cfg->user;
	return onrp_mac_zephyr_port_init(&z->port, &z->mac, &z->lock, phy, cfg, indicate, z);
}

void onrp_mac_zephyr_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	struct onrp_mac_zephyr *z = user;

	if (z != NULL) {
		onrp_mac_zephyr_port_phy_evt(phy, evt, &z->port);
	}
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

	int err = z->mac.running ? -EBUSY
				 : onrp_mac_init(&z->mac, &z->port.env, role, long_id, cfg);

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
