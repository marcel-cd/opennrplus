// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — the MAC keys (S1, K2; plan 5.5), see node_mac.h. The node
 * holds them by Key Index and keeps them across a reset
 * (CONFIG_ONRP_NODE_STORE); here the app's ways to set them: the bench's
 * `mac keys`, the Join Response, the join server's Parameter Update.
 * The keys are never logged; their check values are.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>

#include "node_mac.h"
#include <onrp/node_net.h>

/* One pair under its Key Index alone: seal with it, forget the rest. */
static int alone(uint8_t index, const uint8_t cipher[16], const uint8_t integrity[16])
{
	struct onrp_node *n = node_mac_node();
	int err = onrp_node_keys_set(n, index, cipher, integrity);

	err = err ? err : onrp_node_keys_use(n, index);
	for (uint8_t i = 0; err == 0 && i < 4U; i++) {
		if (i != index) {
			(void)onrp_node_keys_drop(n, i); /* -ENOENT: none there */
		}
	}
	return err;
}

int node_mac_keys_set(const uint8_t cipher[16], const uint8_t integrity[16])
{
	return alone(0, cipher, integrity);
}

int node_mac_keys_set_index(uint8_t index, const uint8_t cipher[16], const uint8_t integrity[16])
{
	return alone(index, cipher, integrity);
}

int node_mac_keys_next(uint8_t index, const uint8_t cipher[16], const uint8_t integrity[16])
{
	/* It replaces the pair under that index, else the one not sealing;
	 * the node seals with it from now on and keeps the other. */
	int err = onrp_node_keys_set(node_mac_node(), index, cipher, integrity);

	return err ? err : onrp_node_keys_use(node_mac_node(), index);
}

/* The pair it seals with; false: none. */
static bool sealing(struct onrp_node_key_info *k)
{
	for (unsigned int i = 0; onrp_node_keys_info(node_mac_node(), i, k) == 0; i++) {
		if (k->seals) {
			return true;
		}
	}
	return false;
}

int node_mac_keys_index(void)
{
	struct onrp_node_key_info k;

	return sealing(&k) ? k.index : -ENOENT;
}

int node_mac_keys_clear(void)
{
	return onrp_node_keys_clear(node_mac_node());
}

bool node_mac_have_keys(void)
{
	struct onrp_node_key_info k;

	return sealing(&k);
}

bool node_mac_keys_kcv(char out[NODE_MAC_KCV_STR_LEN])
{
	struct onrp_node_key_info k;

	BUILD_ASSERT(ONRP_SEC_KCV_LEN == 3U, "the format below prints 3 octets per key");
	if (!sealing(&k)) {
		return false;
	}
	(void)snprintf(out, NODE_MAC_KCV_STR_LEN, "%02x%02x%02x/%02x%02x%02x", k.kcv_cipher[0],
		       k.kcv_cipher[1], k.kcv_cipher[2], k.kcv_integrity[0], k.kcv_integrity[1],
		       k.kcv_integrity[2]);
	return true;
}
