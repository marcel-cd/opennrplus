// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_store — where the join server keeps its nodes: the registry
 * (join_registry.c) and the records of their joins (join_osc.c), in the
 * flash partition "nodes" (NVS, 56 KB), room for JOIN_REGISTRY_MAX nodes
 * with records.
 *
 * Firmware up to 0.5.0 kept them in the partition "nvs" with everything
 * else, full at some dozens of nodes. They move once, at the first start
 * with this firmware; a new image on trial (rule U1) leaves them where the
 * old image finds them and moves them when the trial is over. An image of
 * 0.5.0 put back after that starts without nodes; the ones that join it
 * come to the others with the next newer image (join_store_merge.c).
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "esp_err.h"

/* The two sets of records, each with its own keys (NVS namespaces). */
typedef enum {
	JOIN_STORE_REGISTRY, /* "n<slot>" and "next" */
	JOIN_STORE_RECORDS,  /* "o<Long RD ID>" */
	JOIN_STORE_SETS,
} join_store_set_t;

#define JOIN_STORE_KEY_LEN 8

/* A node, key "n<slot>", slot below JOIN_REGISTRY_MAX. */
#define JOIN_STORE_NODE_VER 1U
typedef struct __attribute__((packed)) {
	uint8_t ver;
	uint8_t eui64[8];
	uint8_t x[32], y[32];
	uint32_t long_rd_id;
	uint16_t hw_model;
	uint8_t how;
} join_store_node_t;

static inline void join_store_node_key(unsigned int slot, char key[JOIN_STORE_KEY_LEN])
{
	(void)snprintf(key, JOIN_STORE_KEY_LEN, "n%03u", slot % 1000U);
}

/* The record of its join (join_osc.c). */
static inline void join_store_record_key(uint32_t long_rd_id, char key[JOIN_STORE_KEY_LEN])
{
	(void)snprintf(key, JOIN_STORE_KEY_LEN, "o%04x", (unsigned int)(long_rd_id & 0xFFFFU));
}

/* Before the registry; brings the nodes to their partition if that is
 * due. Whatever the flash holds the start goes on: ESP_ERR_NO_MEM only. */
esp_err_t join_store_init(void);

/* One record. Any task. Get: *len is the room in v, then the record's
 * length. Set and erase are in the flash when they return ESP_OK; an
 * error leaves what was there. ESP_ERR_NVS_NOT_FOUND: no such record;
 * ESP_ERR_NVS_NOT_ENOUGH_SPACE: full; ESP_ERR_INVALID_STATE: the store
 * is damaged (the log says so) and takes nothing until it is cleared. */
esp_err_t join_store_get(join_store_set_t set, const char *key, void *v, size_t *len);
esp_err_t join_store_set(join_store_set_t set, const char *key, const void *v, size_t len);
esp_err_t join_store_get_u32(join_store_set_t set, const char *key, uint32_t *v);
esp_err_t join_store_set_u32(join_store_set_t set, const char *key, uint32_t v);
esp_err_t join_store_erase(join_store_set_t set, const char *key);

/* All records of a set out (the network is forgotten); a damaged store
 * starts anew with it. */
void join_store_clear(join_store_set_t set);

/* The join task: the nodes still have to move, look again after this
 * many ms (0: no). Tick: move them if the time has come; true: moved, and
 * more may be there than before (join_registry_reload()). */
uint32_t join_store_wait_ms(void);
bool join_store_tick(void);

/* A backup brings the nodes: a damaged store is emptied and in use again,
 * another one stays as it is. ESP_ERR_NOT_FINISHED: a new image is on
 * trial, and until that is over the store has room for a few nodes only.
 * Another error: it takes nothing still. */
esp_err_t join_store_mend(void);

/* The gateway's settings had to be erased ("nvs" unusable), its network
 * with them: its nodes go too. Before join_store_init(). */
void join_store_forget(void);
