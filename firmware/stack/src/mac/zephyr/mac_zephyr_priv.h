// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the MAC core's Zephyr shell. Not an API.
 *
 *   mac_zephyr_port.c   a port: one instance under a caller's mutex,
 *                       PHY events, timer expiry
 *   mac_zephyr.c        the single-instance shell over a port
 *   mac_zephyr_env.c    the environment callbacks the core calls
 *   mac_zephyr_clock.c  now(): the PHY clock from the kernel clock
 */

#ifndef ONRP_MAC_ZEPHYR_PRIV_H_
#define ONRP_MAC_ZEPHYR_PRIV_H_

#include <onrp/mac/zephyr.h>

/* Fill p->env for `phy` (ctx = p). */
void mac_zephyr_env_fill(struct onrp_mac_zephyr_port *p, struct onrp_phy *phy);

/* The PHY's clock now (p->lock held). */
uint64_t mac_zephyr_now(struct onrp_mac_zephyr_port *p);
/* A PHY event reported at PHY time `t`: the mapping never stays behind
 * it (p->lock held). */
void mac_zephyr_clock_seen(struct onrp_mac_zephyr_port *p, uint64_t t);

#endif /* ONRP_MAC_ZEPHYR_PRIV_H_ */
