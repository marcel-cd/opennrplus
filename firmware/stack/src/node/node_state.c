// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: what it keeps across restarts and gives to its instances
 * — the MAC key pairs by Key Index and the one that seals (S1,
 * TS 103 636-4 6.4.3.1; rule K2: the backend decides when to switch, the
 * node holds up to two), the own cost (A1). Each change goes to the
 * instances at once (under the environment's lock), to every new one
 * (node_give()), and to the environment's store (kept).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/hdr.h>
#include <onrp/mac/sec.h>
#include <onrp/node.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>
#include <onrp/util.h>

#include "node_priv.h"

/* The instances it has: a member's PT, a sink's or a router's FT. */
static int instances(struct onrp_node *n, struct onrp_mac **m)
{
	int k = 0;

	if (!n->attached) {
		return 0;
	}
	if (n->pt != NULL && !n->pledge) { /* a pledge's: at its next start */
		m[k++] = n->pt;
	}
	if (n->ft != NULL) {
		m[k++] = n->ft;
	}
	return k;
}

static int slot_of(const struct onrp_node *n, uint8_t index)
{
	for (unsigned int i = 0; i < ONRP_ARRAY_SIZE(n->key); i++) {
		if (n->key[i].valid && n->key[i].index == index) {
			return (int)i;
		}
	}
	return -1;
}

/* Seal with the pair in slot s (locked). */
static void use(struct onrp_node *n, int s)
{
	struct onrp_mac *m[2];
	int k = instances(n, m);

	n->seal = (int8_t)s;
	for (int i = 0; i < k; i++) {
		(void)onrp_mac_keys_use(m[i], n->key[s].index);
	}
}

int onrp_node_keys_set(struct onrp_node *n, uint8_t index, const uint8_t cipher[16],
		       const uint8_t integrity[16])
{
	struct onrp_mac *m[2];
	int s, k;

	if (n == NULL || cipher == NULL || integrity == NULL || index > 3U) {
		return -EINVAL; /* Key Index: 2 bits (-4 6.4.3.1) */
	}
	node_lock(n);
	/* As the MAC (onrp_mac_keys_add()): the pair under index, else a free
	 * slot, else the one not sealing. */
	s = slot_of(n, index);
	for (unsigned int i = 0; s < 0 && i < ONRP_ARRAY_SIZE(n->key); i++) {
		s = n->key[i].valid ? -1 : (int)i;
	}
	if (s < 0) {
		s = n->seal == 0 ? 1 : 0;
	}
	n->key[s].valid = true;
	n->key[s].index = index;
	memcpy(n->key[s].cipher, cipher, 16);
	memcpy(n->key[s].integrity, integrity, 16);
	k = instances(n, m);
	for (int i = 0; i < k; i++) {
		(void)onrp_mac_keys_add(m[i], index, cipher, integrity);
	}
	if (n->seal < 0) {
		use(n, s); /* the first pair seals */
	}
	node_unlock(n);
	node_kept(n);
	return 0;
}

int onrp_node_keys_use(struct onrp_node *n, uint8_t index)
{
	int s;

	if (n == NULL) {
		return -EINVAL;
	}
	node_lock(n);
	s = slot_of(n, index);
	if (s >= 0) {
		use(n, s);
	}
	node_unlock(n);
	if (s < 0) {
		return -ENOENT;
	}
	node_kept(n);
	return 0;
}

int onrp_node_keys_drop(struct onrp_node *n, uint8_t index)
{
	struct onrp_mac *m[2];
	int s, k, err = 0;

	if (n == NULL) {
		return -EINVAL;
	}
	node_lock(n);
	s = slot_of(n, index);
	if (s < 0) {
		err = -ENOENT;
	} else if (s == n->seal) {
		err = -EBUSY; /* seal with the other one first */
	} else {
		memset(&n->key[s], 0, sizeof(n->key[s]));
		k = instances(n, m);
		for (int i = 0; i < k; i++) {
			(void)onrp_mac_keys_drop(m[i], index);
		}
	}
	node_unlock(n);
	if (err == 0) {
		node_kept(n);
	}
	return err;
}

int onrp_node_keys_clear(struct onrp_node *n)
{
	int err = 0;

	if (n == NULL) {
		return -EINVAL;
	}
	node_lock(n);
	if (n->running) {
		err = -EBUSY;
	} else {
		memset(n->key, 0, sizeof(n->key));
		n->seal = -1;
		err = n->attached ? node_reinit(n) : 0; /* the instances forget theirs */
	}
	node_unlock(n);
	if (err == 0) {
		node_kept(n);
	}
	return err;
}

int onrp_node_keys_info(struct onrp_node *n, unsigned int i, struct onrp_node_key_info *out)
{
	int s = -1;

	if (n == NULL || out == NULL) {
		return -EINVAL;
	}
	node_lock(n);
	for (unsigned int k = 0, seen = 0; s < 0 && k < ONRP_ARRAY_SIZE(n->key); k++) {
		if (n->key[k].valid && seen++ == i) {
			s = (int)k;
		}
	}
	if (s >= 0) {
		out->key_index = n->key[s].index;
		out->seals = s == n->seal;
		onrp_sec_key_check_value(n->key[s].cipher, out->kcv_cipher);
		onrp_sec_key_check_value(n->key[s].integrity, out->kcv_integrity);
	}
	node_unlock(n);
	return s >= 0 ? 0 : -ENOENT;
}

int onrp_node_power_constrained_set(struct onrp_node *n, bool on)
{
	if (n == NULL || n->cfg.role != ONRP_NODE_ROLE_NODE) {
		return -EINVAL;
	}
	node_lock(n);
	n->cfg.power_constrained = on;
	if (n->attached && !n->pledge) {
		(void)onrp_mac_power_constrained_set(n->pt, on);
	}
	if (n->attached) {
		(void)onrp_mac_search_on_set(n->pt, !on);
	}
	node_unlock(n);
	return 0;
}

int onrp_node_route_cost_set(struct onrp_node *n, uint8_t cost)
{
	int err = 0;

	if (n == NULL || n->cfg.role != ONRP_NODE_ROLE_NODE) {
		return -EINVAL;
	}
	node_lock(n);
	n->own_cost = cost;
	if (n->attached) {
		err = onrp_mac_own_cost_set(n->pt, cost);
	}
	node_unlock(n);
	node_kept(n);
	return err;
}

/* The MAC reads the broadcast ID as "every gateway" (onrp_mac_pt_ignore_set()). */
_Static_assert(ONRP_NODE_IGNORE_GATEWAYS == ONRP_MAC_LONG_ID_BROADCAST, "one value");

int onrp_node_ignore_parent(struct onrp_node *n, uint32_t long_id)
{
	int err = 0;

	if (n == NULL || n->cfg.role != ONRP_NODE_ROLE_NODE) {
		return -EINVAL;
	}
	node_lock(n);
	n->ignore_ft = long_id;
	if (n->attached) {
		err = onrp_mac_pt_ignore_set(n->pt, long_id);
	}
	node_unlock(n);
	return err;
}

int onrp_node_channel_move(struct onrp_node *n, uint16_t channel)
{
	int err = -EINVAL;

	if (n == NULL) {
		return -EINVAL;
	}
	node_lock(n);
	if (n->attached && n->running && n->ft != NULL && n->ft->running) {
		err = onrp_mac_ft_channel_move(n->ft, channel);
	}
	node_unlock(n);
	return err;
}

int onrp_node_routed_for_set(struct onrp_node *n, uint32_t long_id)
{
	if (n == NULL || n->cfg.role != ONRP_NODE_ROLE_NODE) {
		return -EINVAL;
	}
	node_lock(n);
	n->routed_for = long_id;
	if (n->attached) {
		(void)onrp_mac_routed_for_set(n->pt, long_id);
	}
	node_unlock(n);
	return 0;
}

uint32_t onrp_node_routed_for(const struct onrp_node *n)
{
	return n != NULL ? n->routed_for : 0U;
}
