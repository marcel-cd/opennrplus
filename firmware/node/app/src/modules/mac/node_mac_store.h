// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac_store — the app's own decisions about the MAC, kept across a
 * reset, and what it does with them at boot (doc/stack/mac.org, "Bench
 * setup"):
 *
 *   app/auto  start the PT at boot with the node's keys (1 octet; absent:
 *             on)
 *   app/power battery or mains: Power Const, which the gateway's airtime
 *             profile sees (plan 4.7; 1 octet NODE_MAC_POWER_*; absent: the
 *             board's default)
 *
 * The MAC keys are the node's (CONFIG_ONRP_NODE_STORE, "mac/keys"). Zephyr
 * settings on NVS, in the partition manager's settings_storage partition:
 * on the nRF9151 DK in the internal flash, on the Thingy:91 X the one of
 * Nordic's factory layout in the external flash.
 *
 * Only with CONFIG_ONRP_NODE_MAC_STORE. The measurement builds turn it
 * off (meas.conf): no flash driver, no settings, no autostart; the
 * calls below are then stubs — nothing is stored, nothing starts.
 */

#ifndef NODE_MAC_STORE_H_
#define NODE_MAC_STORE_H_

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

/* `mac power` (plan 4.7): what the node says it is. */
enum { NODE_MAC_POWER_DEFAULT = 0, NODE_MAC_POWER_BATTERY = 1, NODE_MAC_POWER_MAINS = 2 };

#if defined(CONFIG_ONRP_NODE_MAC_STORE)

/* Load the autostart flag, the power setting and whether the node may
 * route. Before node_mac_init(): the node is set up with them. */
int node_mac_store_init(void);

/* May the node route (plan 4.5g; CONFIG_ONRP_NODE_ROUTING): a second MAC
 * instance, its cell. Stored at once; from the next restart. */
int node_mac_store_route_set(bool on);
bool node_mac_store_route(void);

/* Development (plan 4.5g): an FT the node never takes as its parent —
 * boards on one desk all hear each other; 0: none. Stored, at once. */
int node_mac_store_ignore_set(uint32_t long_id);
uint32_t node_mac_store_ignore(void);

/* Start the PT at boot (default on); stored at once. */
int node_mac_store_auto_set(bool on);
bool node_mac_store_auto(void);
/* Battery or mains (NODE_MAC_POWER_*), stored at once; from the next
 * start of the PT. */
int node_mac_store_power_set(uint8_t p);
uint8_t node_mac_store_power(void);

/* Once at boot, after the radio is up: with the node's keys and
 * autostart on, start the PT as `mac pt start` does. Logs one line. */
void node_mac_store_autostart(void);

#else /* !CONFIG_ONRP_NODE_MAC_STORE */

static inline int node_mac_store_init(void)
{
	return 0;
}

static inline int node_mac_store_auto_set(bool on)
{
	(void)on;
	return -ENOTSUP;
}

static inline int node_mac_store_route_set(bool on)
{
	(void)on;
	return -ENOTSUP;
}

static inline bool node_mac_store_route(void)
{
	return false;
}

static inline int node_mac_store_ignore_set(uint32_t long_id)
{
	(void)long_id;
	return -ENOTSUP;
}

static inline uint32_t node_mac_store_ignore(void)
{
	return 0;
}

static inline bool node_mac_store_auto(void)
{
	return false;
}

static inline int node_mac_store_power_set(uint8_t p)
{
	(void)p;
	return -ENOTSUP;
}

static inline uint8_t node_mac_store_power(void)
{
	return NODE_MAC_POWER_DEFAULT;
}

static inline void node_mac_store_autostart(void)
{
}

#endif /* CONFIG_ONRP_NODE_MAC_STORE */

#endif /* NODE_MAC_STORE_H_ */
