// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * identity_store — the identity in flash (module internal):
 *
 *   id/rec  version 1, EUI-64 (8), PSK_JRC (32), serial (17, NUL padded)
 *
 * Zephyr settings on NVS, the settings_storage partition the MAC keys
 * use too (node_mac_store.h: DK internal flash, Thingy:91 X external
 * flash), in its own tree: `mac keys clear` leaves it, a factory reset
 * must as well. Plain flash like the MAC keys (doc/node/identity.md,
 * open points).
 *
 * Only with CONFIG_ONRP_NODE_IDENTITY_STORE; without (the measurement
 * builds) the calls are stubs: no identity, none can be written.
 */

#ifndef IDENTITY_STORE_H_
#define IDENTITY_STORE_H_

#include <errno.h>
#include <stdint.h>

#include "identity.h"

struct identity_rec {
	uint8_t eui64[IDENTITY_EUI64_LEN];
	uint8_t psk[IDENTITY_PSK_LEN];
	char serial[IDENTITY_SERIAL_MAX + 1U];
};

#if defined(CONFIG_ONRP_NODE_IDENTITY_STORE)

/* 0 and *rec filled, -ENOENT none stored, else an errno. */
int identity_store_load(struct identity_rec *rec);
int identity_store_save(const struct identity_rec *rec);
int identity_store_erase(void);

#else /* !CONFIG_ONRP_NODE_IDENTITY_STORE */

static inline int identity_store_load(struct identity_rec *rec)
{
	(void)rec;
	return -ENOENT;
}

static inline int identity_store_save(const struct identity_rec *rec)
{
	(void)rec;
	return -ENOTSUP;
}

static inline int identity_store_erase(void)
{
	return -ENOTSUP;
}

#endif /* CONFIG_ONRP_NODE_IDENTITY_STORE */

#endif /* IDENTITY_STORE_H_ */
