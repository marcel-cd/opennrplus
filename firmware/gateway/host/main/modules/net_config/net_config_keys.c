// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_keys.c
 * @brief The rekey part of the NetworkConfig (K2): the Key
 *        Index of the `!F` pair and a second pair, in NVS
 *        (CFG_NET_KEYS), to the radio as `!K`. Keys never logged.
 */

#include "net_config.h"
#include "net_config_priv.h"

#include <stdatomic.h>
#include <string.h>

#include "config/config.h"
#include "modules/join_server/join_server.h"
#include "modules/slip_bridge/slip_bridge.h"

/* seal_index(1) other_index(1) other_cipher(16) other_integrity(16) */
#define KEYS_BLOB_LEN (2 + 2 * NET_CONFIG_KEY_LEN)

static atomic_uint s_pairs; /* net_config_pairs() */

static void pack(const net_config_keys_t *k, uint8_t *b)
{
	b[0] = k->seal_index;
	b[1] = k->other_index;
	memcpy(&b[2], k->other_cipher, NET_CONFIG_KEY_LEN);
	memcpy(&b[2 + NET_CONFIG_KEY_LEN], k->other_integrity, NET_CONFIG_KEY_LEN);
}

void net_config_keys_get(net_config_keys_t *out)
{
	uint8_t b[KEYS_BLOB_LEN];
	size_t len = 0;

	memset(out, 0, sizeof(*out));
	out->other_index = NET_CONFIG_KEY_NONE;
	if (config_get_blob(CFG_NET_KEYS, b, sizeof(b), &len) == ESP_OK &&
	    len == KEYS_BLOB_LEN && b[0] <= 3u && (b[1] <= 3u || b[1] == NET_CONFIG_KEY_NONE)) {
		out->seal_index = b[0];
		out->other_index = b[1];
		memcpy(out->other_cipher, &b[2], NET_CONFIG_KEY_LEN);
		memcpy(out->other_integrity, &b[2 + NET_CONFIG_KEY_LEN], NET_CONFIG_KEY_LEN);
	}
	memset(b, 0, sizeof(b));
}

esp_err_t net_config_keys_store(const net_config_keys_t *k, bool *changed)
{
	uint8_t old[KEYS_BLOB_LEN], b[KEYS_BLOB_LEN];
	net_config_keys_t was;

	net_config_keys_get(&was);
	pack(&was, old);
	pack(k, b);
	*changed = memcmp(old, b, sizeof(b)) != 0;

	esp_err_t err = *changed ? config_set_blob(CFG_NET_KEYS, b, sizeof(b)) : ESP_OK;

	memset(old, 0, sizeof(old));
	memset(b, 0, sizeof(b));
	memset(&was, 0, sizeof(was));
	return err;
}

static bool same(const uint8_t c1[NET_CONFIG_KEY_LEN], const uint8_t i1[NET_CONFIG_KEY_LEN],
		 const uint8_t c2[NET_CONFIG_KEY_LEN], const uint8_t i2[NET_CONFIG_KEY_LEN])
{
	return memcmp(c1, c2, NET_CONFIG_KEY_LEN) == 0 && memcmp(i1, i2, NET_CONFIG_KEY_LEN) == 0;
}

bool net_config_keys_twice(const net_config_net_t *n, const net_config_keys_t *k)
{
	return k->other_index != NET_CONFIG_KEY_NONE &&
	       same(n->key_cipher, n->key_integrity, k->other_cipher, k->other_integrity);
}

esp_err_t net_config_keys_forget_replaced(const net_config_net_t *n, const net_config_keys_t *k)
{
	net_config_net_t was;
	net_config_keys_t had;
	bool have = net_config_net_get(&was);
	esp_err_t err = ESP_OK;

	net_config_keys_get(&had);
	for (int p = 0; err == ESP_OK && p < 2; p++) {
		uint8_t index = p == 0 ? k->seal_index : k->other_index;
		const uint8_t *c = p == 0 ? n->key_cipher : k->other_cipher;
		const uint8_t *i = p == 0 ? n->key_integrity : k->other_integrity;
		bool kept = (have && index == had.seal_index &&
			     same(c, i, was.key_cipher, was.key_integrity)) ||
			    (index == had.other_index &&
			     same(c, i, had.other_cipher, had.other_integrity));

		if (index != NET_CONFIG_KEY_NONE && !kept) {
			/* First: from here on nothing made of the pair before
			 * counts, so no record names the index again after it
			 * was cleared. */
			atomic_fetch_add(&s_pairs, 1u);
			err = join_server_pair_changes(index);
		}
	}
	memset(&was, 0, sizeof(was));
	memset(&had, 0, sizeof(had));
	return err;
}

void net_config_keys_push(const net_config_net_t *n)
{
	net_config_keys_t k;

	net_config_keys_get(&k);
	(void)slip_bridge_send_keys(k.seal_index, n->key_cipher, n->key_integrity, k.other_index,
	                            k.other_cipher, k.other_integrity);
	memset(&k, 0, sizeof(k));
}

unsigned int net_config_pairs(void)
{
	return atomic_load(&s_pairs);
}

bool net_config_keys_all(net_config_net_t *net, net_config_keys_t *keys, unsigned int *pairs)
{
	net_config_lock();
	bool have = net_config_net_get(net);

	net_config_keys_get(keys);
	*pairs = net_config_pairs();
	net_config_unlock();
	return have;
}

bool net_config_keys_newest(uint8_t *index, uint8_t cipher[NET_CONFIG_KEY_LEN],
                            uint8_t integrity[NET_CONFIG_KEY_LEN], uint8_t *seal,
                            unsigned int *pairs)
{
	net_config_net_t n;
	net_config_keys_t k;
	bool have = net_config_keys_all(&n, &k, pairs);

	*seal = k.seal_index;
	if (have && k.other_index == ((k.seal_index + 1u) & 3u)) {
		*index = k.other_index; /* handed out now */
		memcpy(cipher, k.other_cipher, NET_CONFIG_KEY_LEN);
		memcpy(integrity, k.other_integrity, NET_CONFIG_KEY_LEN);
	} else if (have) {
		*index = k.seal_index;
		memcpy(cipher, n.key_cipher, NET_CONFIG_KEY_LEN);
		memcpy(integrity, n.key_integrity, NET_CONFIG_KEY_LEN);
	}
	memset(&n, 0, sizeof(n));
	memset(&k, 0, sizeof(k));
	return have;
}
