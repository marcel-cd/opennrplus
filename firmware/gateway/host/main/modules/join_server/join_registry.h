// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_registry — the nodes this gateway's join server admitted
 * (doc/architecture.org J3), and the members of other gateways it
 * serves with their join record from the cloud: EUI-64, public
 * key (kept at the first join, K1), Long RD ID, hardware model, how it
 * came in. In NVS
 * (namespace "join", one record per node), an index in RAM with the
 * key's fingerprint for the comparison. Reported to the cloud
 * (join_report.h).
 *
 * Long RD IDs: from this gateway's block of the NetworkConfig,
 * else from JOIN_REGISTRY_LONG_ID_FIRST up (standalone); never
 * one in use (the registry, the cloud's roster, the sink's).
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define JOIN_REGISTRY_MAX           128U
#define JOIN_REGISTRY_FP_LEN        16U
#define JOIN_REGISTRY_LONG_ID_FIRST 0x0100U
#define JOIN_REGISTRY_LONG_ID_LAST  0xEFFFU /* the join server's range, doc/node/identity.org */

typedef enum {
	JOIN_HOW_LOCAL = 1,  /* the window at the gateway (J2) */
	JOIN_HOW_REMOTE = 2, /* approved by the operator */
	JOIN_HOW_KNOWN = 3,  /* registered beforehand */
	/* Admitted by another gateway's join server: here with its join record
	 * from the cloud. Not a way of admission: reported as
	 * unspecified, the cloud knows how the node came in. */
	JOIN_HOW_CLOUD = 4,
} join_how_t;

typedef struct {
	uint8_t eui64[8];
	uint8_t fp[JOIN_REGISTRY_FP_LEN]; /* onrp_edhoc_fingerprint() of its key */
	uint32_t long_rd_id;
	uint16_t hw_model;
	uint8_t how; /* join_how_t */
	uint32_t heard_s; /* its last message here, in seconds since the start; 0: none */
} join_registry_entry_t;

esp_err_t join_registry_init(void);
/* The join task: the nodes move to their own partition when the time has
 * come (join_store_tick()), and the registry is what the store has then,
 * in one step for every other task. true: it happened. */
bool join_registry_settle(void);

/* A message from it arrived at this gateway. false: not in the registry. */
bool join_registry_heard(const uint8_t eui64[8], uint32_t now_s);

/* The entry of eui64 (a copy), false if none. */
bool join_registry_find(const uint8_t eui64[8], join_registry_entry_t *out);

/* Admit a node: a Long RD ID drawn (long_rd_id 0) or the one it has
 * (JOIN_HOW_CLOUD: the cloud's; a backup's), the record stored. *out the
 * entry. ESP_ERR_NO_MEM: the registry is full, no Long RD ID is free, or
 * the node or the Long RD ID it has is in the registry already. */
esp_err_t join_registry_add(const uint8_t eui64[8], const uint8_t x[32], const uint8_t y[32],
			    uint16_t hw_model, join_how_t how, uint32_t long_rd_id,
			    join_registry_entry_t *out);

/* Its public key (P-256 x, y) from NVS. ESP_ERR_NOT_FOUND if not there. */
esp_err_t join_registry_key(const uint8_t eui64[8], uint8_t x[32], uint8_t y[32]);

/* A new hardware model reported by a known node. */
esp_err_t join_registry_set_hw_model(const uint8_t eui64[8], uint16_t hw_model);

/* ESP_ERR_NOT_FOUND if not there. */
esp_err_t join_registry_remove(const uint8_t eui64[8]);

/* Every node out, in RAM and NVS, and the Long RD IDs drawn from the
 * start again: the network they were admitted to is forgotten. */
void join_registry_clear(void);

/* Every entry (a copy each), until visit returns false. Any task. */
typedef bool (*join_registry_visit_fn)(const join_registry_entry_t *e, void *user);
void join_registry_iter(join_registry_visit_fn visit, void *user);

/* The nodes in the registry; 0 before join_registry_init(). Any task. */
unsigned int join_registry_count(void);

/* Whether this gateway surely has no nodes: the registry is loaded, holds
 * none, and no record in NVS was left that this firmware could not read.
 * For decisions that would give nodes away (cloud/hello_ask.c): a count
 * of 0 also means "not loaded yet". Any task. */
bool join_registry_is_empty(void);

/* How often a node came into the registry or left it, since the gateway
 * was new (join_changes.c): never back. Any task. */
uint32_t join_registry_changes(void);
