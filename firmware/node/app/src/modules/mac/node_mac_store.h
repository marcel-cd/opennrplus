// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac_store — what the node keeps for the MAC across a reset, and
 * what it does with it at boot (doc/stack/mac.org, "Bench setup"):
 *
 *   mac/keys  the MAC security mode 1 key pair (S1, pre-shared until
 *             CoJP): cipher key, then integrity key, 16 octets each
 *   mac/auto  start the PT at boot with them (1 octet; absent: on)
 *   mac/power battery or mains: Power Const, which the gateway's
 *             airtime policy sees (plan 4.7; 1 octet NODE_MAC_POWER_*;
 *             absent: the board's default)
 *
 * Zephyr settings on NVS, in the partition manager's settings_storage
 * partition: on the nRF9151 DK in the internal flash (added by the
 * partition manager at the end of the non-secure flash), on the
 * Thingy:91 X the one of Nordic's factory layout in the external flash.
 * Plain flash, for the bench: CoJP and protected storage replace it
 * (doc/stack/mac.org, open points).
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

/* Load the stored keys into the MAC (node_mac_keys_set()) and the
 * autostart flag. After node_mac_init(), before the radio. */
int node_mac_store_init(void);

/* Store the keys node_mac holds (node_mac_keys_get(): one or two pairs
 * by Key Index), or delete them. 0 or a negative errno of the settings
 * subsystem. */
int node_mac_store_keys_save(void);
int node_mac_store_keys_clear(void);
/* The keys in RAM are the stored ones. */
bool node_mac_store_have_keys(void);

/* Start the PT at boot (default on); stored at once. */
int node_mac_store_auto_set(bool on);
bool node_mac_store_auto(void);
/* Battery or mains (NODE_MAC_POWER_*), stored at once; from the next
 * start of the PT. */
int node_mac_store_power_set(uint8_t p);
uint8_t node_mac_store_power(void);

/* Once at boot, after the radio is up: with stored keys and autostart
 * on, start the PT as `mac pt start` does. Logs one line. */
void node_mac_store_autostart(void);

#else /* !CONFIG_ONRP_NODE_MAC_STORE */

static inline int node_mac_store_init(void)
{
	return 0;
}

static inline int node_mac_store_keys_save(void)
{
	return -ENOTSUP;
}

static inline int node_mac_store_keys_clear(void)
{
	return -ENOTSUP;
}

static inline bool node_mac_store_have_keys(void)
{
	return false;
}

static inline int node_mac_store_auto_set(bool on)
{
	(void)on;
	return -ENOTSUP;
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
