// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac_store — what the node keeps for the MAC across a reset, and
 * what it does with it at boot (doc/stack/mac.md, "Bench setup"):
 *
 *   mac/keys  the MAC security mode 1 key pair (S1, pre-shared until
 *             CoJP): cipher key, then integrity key, 16 octets each
 *   mac/auto  start the PT at boot with them (1 octet; absent: on)
 *
 * Zephyr settings on NVS, in the partition manager's settings_storage
 * partition: on the nRF9151 DK in the internal flash (added by the
 * partition manager at the end of the non-secure flash), on the
 * Thingy:91 X the one of Nordic's factory layout in the external flash.
 * Plain flash, for the bench: CoJP and protected storage replace it
 * (doc/stack/mac.md, open points).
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

#if defined(CONFIG_ONRP_NODE_MAC_STORE)

/* Load the stored keys into the MAC (node_mac_keys_set()) and the
 * autostart flag. After node_mac_init(), before the radio. */
int node_mac_store_init(void);

/* Store the key pair (given to the MAC with node_mac_keys_set() first),
 * or delete it. 0 or a negative errno of the settings subsystem. */
int node_mac_store_keys_save(const uint8_t cipher[16], const uint8_t integrity[16]);
int node_mac_store_keys_clear(void);
/* The keys in RAM are the stored ones. */
bool node_mac_store_have_keys(void);

/* Start the PT at boot (default on); stored at once. */
int node_mac_store_auto_set(bool on);
bool node_mac_store_auto(void);

/* Once at boot, after the radio is up: with stored keys and autostart
 * on, start the PT as `mac pt start` does. Logs one line. */
void node_mac_store_autostart(void);

#else /* !CONFIG_ONRP_NODE_MAC_STORE */

static inline int node_mac_store_init(void)
{
	return 0;
}

static inline int node_mac_store_keys_save(const uint8_t cipher[16], const uint8_t integrity[16])
{
	(void)cipher;
	(void)integrity;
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

static inline void node_mac_store_autostart(void)
{
}

#endif /* CONFIG_ONRP_NODE_MAC_STORE */

#endif /* NODE_MAC_STORE_H_ */
