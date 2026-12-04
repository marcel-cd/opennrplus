// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * identity_store — the identity in flash (module internal, with
 * CONFIG_ONRP_NODE_IDENTITY_STORE):
 *
 *   id/rec  version 2: EUI-64 (8), P-256 private key (32), serial (17,
 *           NUL padded). Version 1 (plan 5.1 before the rework) had a
 *           PSK in place of the key: loaded without it (has_key false),
 *           the caller makes a key pair and saves version 2.
 *
 * Zephyr settings on NVS, the settings_storage partition the MAC keys
 * use too (node_mac_store.h: DK internal flash, Thingy:91 X external
 * flash), in its own tree. Plain flash (doc/node/identity.org).
 */

#ifndef IDENTITY_STORE_H_
#define IDENTITY_STORE_H_

#include <stdbool.h>
#include <stdint.h>

#include "identity.h"

struct identity_rec {
	uint8_t eui64[IDENTITY_EUI64_LEN];
	uint8_t sk[IDENTITY_KEY_LEN];
	char serial[IDENTITY_SERIAL_MAX + 1U];
	bool has_key;
};

/* 0 and *rec filled, -ENOENT none stored, else an errno. */
int identity_store_load(struct identity_rec *rec);
int identity_store_save(const struct identity_rec *rec);
int identity_store_erase(void);

#endif /* IDENTITY_STORE_H_ */
