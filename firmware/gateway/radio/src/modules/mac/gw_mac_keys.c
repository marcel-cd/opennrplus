// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The FT's MAC keys (plan 5.5, doc/architecture.org K2): the host's `!K`
 * names the pair to seal with and a second one to open with, each under
 * its Key Index (TS 103 636-4 6.4.3.1) — during a rekey the next pair
 * while the nodes get it, the previous one in the grace after the
 * switch. Kept here across a restart of the FT; without a `!K` the `!F`
 * pair under Key Index 0, as before link version 4. Keys are never
 * logged; the Key Indexes are.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/mac/core.h>

#include "gw_mac.h"
#include "link.h"

LOG_MODULE_DECLARE(gw_mac, CONFIG_APP_LOG_LEVEL);

static struct k_spinlock lock;
static struct link_keys keys;
static bool have_keys;

static bool keys_get(struct link_keys *out)
{
	k_spinlock_key_t key = k_spin_lock(&lock);
	bool have = have_keys;

	*out = keys;
	k_spin_unlock(&lock, key);
	return have;
}

int gw_mac_keys_give(struct onrp_mac *m, const struct link_net_cfg *c)
{
	struct link_keys k;
	int err;

	if (!keys_get(&k)) {
		return onrp_mac_keys_set(m, c->key_cipher, c->key_integrity);
	}
	err = onrp_mac_keys_set(m, k.seal_cipher, k.seal_integrity); /* Key Index 0 */
	if (err == 0 && k.seal_index != 0U) {
		err = onrp_mac_keys_add(m, k.seal_index, k.seal_cipher, k.seal_integrity);
		err = err ? err : onrp_mac_keys_use(m, k.seal_index);
		(void)onrp_mac_keys_drop(m, 0);
	}
	if (err == 0 && k.other_index != LINK_KEY_NONE && k.other_index != k.seal_index) {
		err = onrp_mac_keys_add(m, k.other_index, k.other_cipher, k.other_integrity);
	}
	memset(&k, 0, sizeof(k));
	return err;
}

/* `!K` (link work queue). */
static void on_keys(const struct link_keys *k)
{
	k_spinlock_key_t key = k_spin_lock(&lock);
	bool same = have_keys && memcmp(&keys, k, sizeof(keys)) == 0;

	keys = *k;
	have_keys = true;
	k_spin_unlock(&lock, key);
	if (same) {
		return; /* idempotent */
	}

	struct link_net_cfg c;
	struct onrp_mac *m = gw_mac_lock();
	int err = 0;

	(void)link_net_cfg_get(&c);
	if (m != NULL) {
		err = gw_mac_keys_give(m, &c);
		gw_mac_unlock();
	}
	memset(&c, 0, sizeof(c));
	if (k->other_index == LINK_KEY_NONE) {
		LOG_INF("MAC keys: Key Index %u (%d)", k->seal_index, err);
	} else {
		LOG_INF("MAC keys: seals with Key Index %u, opens %u too (%d)", k->seal_index,
			k->other_index, err);
	}
}

void gw_mac_keys_init(void)
{
	link_keys_handler_set(on_keys);
}
