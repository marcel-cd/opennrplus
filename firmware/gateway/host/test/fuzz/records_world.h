// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What stands around the join server's readers in fuzz_join_records.c
 * (records_world.c): the store behind join_store.h, in RAM, where a
 * record can be damaged. */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "modules/join_server/join_store.h"

#define R_RECORDS 24U
#define R_BLOB    160U

struct r_record {
	bool used;
	join_store_set_t set;
	char key[JOIN_STORE_KEY_LEN];
	uint8_t blob[R_BLOB];
	size_t len;
};

extern struct r_record r_store[R_RECORDS];
/* This gateway's block of Long RD IDs, 0: none (no cloud). */
extern uint32_t r_block_first;

/* The record under this key; NULL: none. */
struct r_record *r_find(join_store_set_t set, const char *key);
