// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — the MAC security mode 1 keys (S1) in RAM: up to two pairs
 * by Key Index (TS 103 636-4 6.4.3.1; K2, plan 5.5), the one the node
 * seals with and a second one; given to the running instance at once
 * and to every new one at its start; shown only as key check values.
 * node_mac_store.c keeps them in flash.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>

#include <onrp/mac/core.h>
#include <onrp/mac/sec.h>

#include "node_mac.h"
#include "node_mac_priv.h"

static struct node_mac_keyset set;

static int give(struct onrp_mac *m, const struct node_mac_keyset *s)
{
	const struct node_mac_key *seal = &s->k[s->seal];
	int err;

	if (s->n == 0U) {
		return 0;
	}
	err = onrp_mac_keys_set(m, seal->cipher, seal->integrity); /* Key Index 0 */
	if (err == 0 && seal->index != 0U) {
		err = onrp_mac_keys_add(m, seal->index, seal->cipher, seal->integrity);
		err = err ? err : onrp_mac_keys_use(m, seal->index);
		(void)onrp_mac_keys_drop(m, 0);
	}
	if (err == 0 && s->n == 2U) {
		const struct node_mac_key *o = &s->k[1U - s->seal];

		err = onrp_mac_keys_add(m, o->index, o->cipher, o->integrity);
	}
	return err;
}

int node_mac_keys_give(struct onrp_mac *m)
{
	return give(m, &set);
}

int node_mac_keys_put(const struct node_mac_keyset *in)
{
	if (in->n > 2U || in->seal >= 2U || (in->n > 0U && in->seal >= in->n) ||
	    in->k[0].index > 3U || in->k[1].index > 3U) {
		return -EINVAL;
	}

	struct onrp_mac *m = onrp_mac_zephyr_lock(node_mac_zephyr());
	int err = give(m, in);

	onrp_mac_zephyr_unlock(node_mac_zephyr());
	if (err == 0) {
		set = *in;
	}
	return err;
}

int node_mac_keys_set_index(uint8_t index, const uint8_t cipher[16], const uint8_t integrity[16])
{
	struct node_mac_keyset s = {.n = 1, .k[0].index = index};

	memcpy(s.k[0].cipher, cipher, 16);
	memcpy(s.k[0].integrity, integrity, 16);

	int err = node_mac_keys_put(&s);

	memset(&s, 0, sizeof(s));
	return err;
}

int node_mac_keys_set(const uint8_t cipher[16], const uint8_t integrity[16])
{
	return node_mac_keys_set_index(0, cipher, integrity);
}

int node_mac_keys_next(uint8_t index, const uint8_t cipher[16], const uint8_t integrity[16])
{
	struct node_mac_keyset s = set;
	uint8_t i;

	if (s.n == 0U) {
		return node_mac_keys_set_index(index, cipher, integrity);
	}
	/* The pair under that index, else the slot not sealing; seal with it. */
	i = s.k[s.seal].index == index ? s.seal : (uint8_t)(1U - s.seal);
	s.k[i].index = index;
	memcpy(s.k[i].cipher, cipher, 16);
	memcpy(s.k[i].integrity, integrity, 16);
	s.seal = i;
	s.n = i == 1U || s.n == 2U ? 2U : s.n;

	int err = node_mac_keys_put(&s);

	memset(&s, 0, sizeof(s));
	return err;
}

void node_mac_keys_get(struct node_mac_keyset *out)
{
	*out = set;
}

int node_mac_keys_index(void)
{
	return set.n == 0U ? -ENOENT : set.k[set.seal].index;
}

void node_mac_keys_clear(void)
{
	memset(&set, 0, sizeof(set));
}

bool node_mac_have_keys(void)
{
	return set.n > 0U;
}

bool node_mac_keys_kcv(char out[NODE_MAC_KCV_STR_LEN])
{
	uint8_t c[ONRP_SEC_KCV_LEN], k[ONRP_SEC_KCV_LEN];

	BUILD_ASSERT(ONRP_SEC_KCV_LEN == 3U, "the format below prints 3 octets per key");
	if (set.n == 0U) {
		return false;
	}
	onrp_sec_key_check_value(set.k[set.seal].cipher, c);
	onrp_sec_key_check_value(set.k[set.seal].integrity, k);
	(void)snprintf(out, NODE_MAC_KCV_STR_LEN, "%02x%02x%02x/%02x%02x%02x", c[0], c[1], c[2],
		       k[0], k[1], k[2]);
	return true;
}
