// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — the MAC security mode 1 keys (S1) in RAM: given to the
 * running instance at once and to every new one at its start; shown
 * only as key check values. node_mac_store.c keeps them in flash.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>

#include <onrp/mac/core.h>
#include <onrp/mac/sec.h>

#include "node_mac.h"
#include "node_mac_priv.h"

static uint8_t key_cipher[16], key_integrity[16];
static bool have_keys;

int node_mac_keys_give(struct onrp_mac *m)
{
	return have_keys ? onrp_mac_keys_set(m, key_cipher, key_integrity) : 0;
}

int node_mac_keys_set(const uint8_t cipher[16], const uint8_t integrity[16])
{
	struct onrp_mac *m = onrp_mac_zephyr_lock(node_mac_zephyr());
	int err = onrp_mac_keys_set(m, cipher, integrity);

	onrp_mac_zephyr_unlock(node_mac_zephyr());
	if (err == 0) {
		memcpy(key_cipher, cipher, sizeof(key_cipher));
		memcpy(key_integrity, integrity, sizeof(key_integrity));
		have_keys = true;
	}
	return err;
}

void node_mac_keys_clear(void)
{
	have_keys = false;
	memset(key_cipher, 0, sizeof(key_cipher));
	memset(key_integrity, 0, sizeof(key_integrity));
}

bool node_mac_have_keys(void)
{
	return have_keys;
}

bool node_mac_keys_kcv(char out[NODE_MAC_KCV_STR_LEN])
{
	uint8_t c[ONRP_SEC_KCV_LEN], k[ONRP_SEC_KCV_LEN];

	BUILD_ASSERT(ONRP_SEC_KCV_LEN == 3U, "the format below prints 3 octets per key");
	if (!have_keys) {
		return false;
	}
	onrp_sec_key_check_value(key_cipher, c);
	onrp_sec_key_check_value(key_integrity, k);
	(void)snprintf(out, NODE_MAC_KCV_STR_LEN, "%02x%02x%02x/%02x%02x%02x", c[0], c[1], c[2],
		       k[0], k[1], k[2]);
	return true;
}
