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
#include <onrp/node_net.h>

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

/* The node holds exactly these: seal with one, open with the other too,
 * forget the rest (Key Index 0..3). */
static int put(struct onrp_node *n, uint8_t seal, const uint8_t *sc, const uint8_t *si,
	       uint8_t other, const uint8_t *oc, const uint8_t *oi)
{
	int err = onrp_node_keys_set(n, seal, sc, si);

	err = err ? err : onrp_node_keys_use(n, seal);
	if (err == 0 && other != LINK_KEY_NONE && other != seal) {
		err = onrp_node_keys_set(n, other, oc, oi);
	}
	for (uint8_t i = 0; err == 0 && i < 4U; i++) {
		if (i != seal && i != other) {
			(void)onrp_node_keys_drop(n, i); /* -ENOENT: none there */
		}
	}
	return err;
}

int gw_mac_keys_give(struct onrp_node *n, const struct link_net_cfg *c)
{
	struct link_keys k;
	int err;

	if (!keys_get(&k)) {
		return put(n, 0, c->key_cipher, c->key_integrity, LINK_KEY_NONE, NULL, NULL);
	}
	err = put(n, k.seal_index, k.seal_cipher, k.seal_integrity, k.other_index, k.other_cipher,
		  k.other_integrity);
	memset(&k, 0, sizeof(k));
	return err;
}

/* The host has no network any more (an `!F` that is not usable): the
 * `!K` pairs and the node's copies go, so that no key of a network the
 * gateway left stays in RAM. */
void gw_mac_keys_forget(struct onrp_node *n)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	memset(&keys, 0, sizeof(keys));
	have_keys = false;
	k_spin_unlock(&lock, key);
	(void)onrp_node_keys_clear(n);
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
	int err;

	(void)link_net_cfg_get(&c);
	err = gw_mac_keys_give(gw_mac_node(), &c); /* the node keeps them for its next start */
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
