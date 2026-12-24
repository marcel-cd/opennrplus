// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC's two key pairs by Key Index (S1, K2; TS 103 636-4 6.4.3.1):
 * the public calls of <onrp/mac/core.h> and the core's helpers
 * (core_priv.h). A rekey hands out the next pair first (opened only),
 * then the MAC seals with it, then the old one goes. With each new pair a
 * PT forgets which FTs gave it no valid answer (pt_trust.c).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/mac/sec.h>
#include <onrp/mac/state.h>

#include "assoc_priv.h"

#define KEY_INDEX_MAX 3U

static int slot_of(const struct onrp_mac *mac, uint8_t index)
{
	for (int i = 0; i < 2; i++) {
		if (mac->keys[i].k.ready && mac->keys[i].index == index) {
			return i;
		}
	}
	return -1;
}

int onrp_mac_keys_add(struct onrp_mac *mac, uint8_t index, const uint8_t cipher_key[16],
		      const uint8_t integrity_key[16])
{
	if (mac == NULL || index > KEY_INDEX_MAX) {
		return -EINVAL;
	}

	int i = slot_of(mac, index);

	if (i < 0) {
		/* Without keys the first pair seals. */
		i = mac->keys[mac->key_seal].k.ready ? 1 - mac->key_seal : mac->key_seal;
	}
	onrp_sec_keys_destroy(&mac->keys[i].k);

	int err = onrp_sec_keys_import(&mac->keys[i].k, integrity_key, cipher_key);

	mac->keys[i].index = index;
	mac_pt_trust_reset(mac);
	return err;
}

int onrp_mac_keys_use(struct onrp_mac *mac, uint8_t index)
{
	if (mac == NULL) {
		return -EINVAL;
	}

	int i = slot_of(mac, index);

	if (i < 0) {
		return -ENOENT;
	}
	mac->key_seal = (uint8_t)i;
	mac_pt_trust_reset(mac);
	return 0;
}

int onrp_mac_keys_drop(struct onrp_mac *mac, uint8_t index)
{
	if (mac == NULL) {
		return -EINVAL;
	}

	int i = slot_of(mac, index);

	if (i < 0) {
		return -ENOENT;
	}
	if (i == mac->key_seal) {
		return -EBUSY;
	}
	onrp_sec_keys_destroy(&mac->keys[i].k);
	return 0;
}

int onrp_mac_keys_index(const struct onrp_mac *mac)
{
	if (mac == NULL || !mac->keys[mac->key_seal].k.ready) {
		return -ENOENT;
	}
	return mac->keys[mac->key_seal].index;
}

int onrp_mac_keys_set(struct onrp_mac *mac, const uint8_t cipher_key[16],
		      const uint8_t integrity_key[16])
{
	if (mac == NULL || mac->env == NULL) {
		return -EINVAL;
	}
	onrp_sec_keys_destroy(&mac->keys[0].k);
	onrp_sec_keys_destroy(&mac->keys[1].k);
	mac->key_seal = 0;
	mac->keys[0].index = 0;
	mac_pt_trust_reset(mac);
	return onrp_sec_keys_import(&mac->keys[0].k, integrity_key, cipher_key);
}

bool mac_keys_ready(const struct onrp_mac *mac)
{
	return mac->keys[mac->key_seal].k.ready;
}

const struct onrp_sec_keys *mac_keys_seal(const struct onrp_mac *mac, uint8_t *index)
{
	if (index != NULL) {
		*index = mac->keys[mac->key_seal].index;
	}
	return &mac->keys[mac->key_seal].k;
}

const struct onrp_sec_keys *mac_keys_seal_pref(const struct onrp_mac *mac, uint8_t pref,
					       uint8_t *index)
{
	int i = pref != 0U ? slot_of(mac, (uint8_t)(pref - 1U)) : -1;

	if (i < 0) {
		return mac_keys_seal(mac, index);
	}
	if (index != NULL) {
		*index = mac->keys[i].index;
	}
	return &mac->keys[i].k;
}

int mac_keys_open(const struct onrp_mac *mac, bool named, uint8_t index,
		  const struct onrp_sec_iv *iv, uint8_t *pdu, size_t len, uint8_t *used)
{
	if (named) {
		int i = slot_of(mac, index);

		/* A Key Index we do not hold: not ours to open (a node that
		 * missed a rekey, or one removed, K2). */
		if (i < 0) {
			return -EACCES;
		}
		*used = index;
		return onrp_sec_open(&mac->keys[i].k, iv, pdu, len);
	}

	const uint8_t s[2] = {mac->key_seal, (uint8_t)(1U - mac->key_seal)};
	const struct onrp_sec_keys *const k[2] = {&mac->keys[s[0]].k, &mac->keys[s[1]].k};
	size_t which = 0;
	int n = onrp_sec_open_any(k, 2, iv, pdu, len, &which);

	*used = mac->keys[s[which]].index;
	return n;
}
