// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: what it keeps across restarts and gives to its instances
 * (plan 4.5n) — the MAC key pairs by Key Index and the one that seals (S1,
 * TS 103 636-4 6.4.3.1; rule K2: the backend decides when to switch, the
 * node holds up to two), the own cost (A1). Each change goes to the
 * running instances at once and to every new one (node_give()).
 */

#include <errno.h>
#include <string.h>

#include <onrp/node.h>
#include <onrp/util.h>

#include "node_priv.h"

/* The instances it has: a member's PT, a sink's or a router's FT. */
static int instances(struct onrp_node *n, struct onrp_mac **m)
{
	int k = 0;

	if (n->cfg.role == ONRP_NODE_MEMBER) {
		m[k++] = &n->pt;
	}
	if (n->cfg.role == ONRP_NODE_SINK || n->cfg.may_route) {
		m[k++] = &n->ft;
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

int onrp_node_keys_set(struct onrp_node *n, uint8_t index, const uint8_t cipher[16],
		       const uint8_t integrity[16])
{
	struct onrp_mac *m[2];
	int s, k;

	if (n == NULL || cipher == NULL || integrity == NULL) {
		return -EINVAL;
	}
	s = slot_of(n, index);
	for (unsigned int i = 0; s < 0 && i < ONRP_ARRAY_SIZE(n->key); i++) {
		s = n->key[i].valid ? -1 : (int)i;
	}
	if (s < 0) {
		return -ENOSPC; /* two pairs: drop one first */
	}
	n->key[s].valid = true;
	n->key[s].index = index;
	memcpy(n->key[s].cipher, cipher, 16);
	memcpy(n->key[s].integrity, integrity, 16);
	k = instances(n, m);
	for (int i = 0; i < k && n->attached; i++) {
		(void)onrp_mac_keys_add(m[i], index, cipher, integrity);
	}
	if (n->seal < 0) {
		return onrp_node_keys_use(n, index); /* the first pair seals */
	}
	return 0;
}

int onrp_node_keys_use(struct onrp_node *n, uint8_t index)
{
	struct onrp_mac *m[2];
	int s = n != NULL ? slot_of(n, index) : -1;
	int k;

	if (s < 0) {
		return -ENOENT;
	}
	n->seal = (int8_t)s;
	k = instances(n, m);
	for (int i = 0; i < k && n->attached; i++) {
		(void)onrp_mac_keys_use(m[i], index);
	}
	return 0;
}

int onrp_node_keys_drop(struct onrp_node *n, uint8_t index)
{
	struct onrp_mac *m[2];
	int s = n != NULL ? slot_of(n, index) : -1;
	int k;

	if (s < 0) {
		return -ENOENT;
	}
	if (s == n->seal) {
		return -EBUSY; /* seal with the other one first */
	}
	memset(&n->key[s], 0, sizeof(n->key[s]));
	k = instances(n, m);
	for (int i = 0; i < k && n->attached; i++) {
		(void)onrp_mac_keys_drop(m[i], index);
	}
	return 0;
}

int onrp_node_cost_set(struct onrp_node *n, uint8_t cost)
{
	if (n == NULL || n->cfg.role != ONRP_NODE_MEMBER) {
		return -EINVAL;
	}
	n->own_cost = cost;
	return n->attached ? onrp_mac_own_cost_set(&n->pt, cost) : 0;
}
