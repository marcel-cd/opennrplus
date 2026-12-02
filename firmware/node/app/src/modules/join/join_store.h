// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_store — the network this node joined (plan 5.2): its Network ID,
 * the Long RD ID the join server gave, and the network's join key
 * pinned at the first join (doc/architecture.md K1). Zephyr settings
 * "join/net", next to "mac/keys" (the MAC keys of the same join,
 * node_mac_store.h) and "id/rec" (the identity).
 */

#ifndef JOIN_STORE_H_
#define JOIN_STORE_H_

#include <stdbool.h>
#include <stdint.h>

struct join_membership {
	uint32_t network_id;
	uint32_t long_rd_id;
	uint8_t x[32], y[32]; /* the network's join key */
	uint32_t report_interval_s; /* the Join Response's (C1); 0: none given */
};

/* Load the "join" settings (after settings_subsys_init()). */
int join_store_init(void);
/* The stored membership, false if this node joined none. */
bool join_store_get(struct join_membership *out);
int join_store_save(const struct join_membership *m);
int join_store_clear(void);

#endif /* JOIN_STORE_H_ */
