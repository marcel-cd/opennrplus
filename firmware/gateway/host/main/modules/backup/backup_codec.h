// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a backup holds, as octets (doc/gateway/network-owner.org, Backup):
 * what must survive a dead gateway host — the Network ID, the sink's Long
 * RD ID, the block of the nodes' Long RD IDs, the join key, the admitted
 * nodes. Not the MAC keys or the join records: a new board makes new
 * keys, and every node joins again by itself (K2) with its old Long RD
 * ID. Little-endian:
 *   magic "ONRPBK" | version 1 | Network ID (4) | sink (4) | block first
 *   (4) | last (4) | join private key (32) | count (2) | per node: EUI-64
 *   (8) | x (32) | y (32) | Long RD ID (4) | model (2) | how (1)
 * Plain C, no ESP-IDF: tested on the PC (test/t_backup.c).
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#define BACKUP_VERSION   1U
#define BACKUP_NODES_MAX 128U /* JOIN_REGISTRY_MAX */
#define BACKUP_HEAD_LEN  (6U + 1U + 4U + 4U + 4U + 4U + 32U + 2U)
#define BACKUP_NODE_LEN  (8U + 32U + 32U + 4U + 2U + 1U)
#define BACKUP_PLAIN_MAX (BACKUP_HEAD_LEN + BACKUP_NODES_MAX * BACKUP_NODE_LEN)

typedef struct {
	uint8_t eui64[8];
	uint8_t x[32], y[32]; /* its P-256 public key, kept at its first join (K1) */
	uint32_t long_rd_id;
	uint16_t model;
	uint8_t how; /* join_how_t */
} backup_node_t;

typedef struct {
	uint32_t network_id;
	uint32_t sink_long_rd_id;
	uint32_t long_first, long_last;
	uint8_t join_key[32]; /* P-256 private key; never logged */
	uint16_t count;
	backup_node_t node[BACKUP_NODES_MAX];
} backup_t;

/* b as octets into out: their number, 0 if count is above
 * BACKUP_NODES_MAX or cap below what they need. */
size_t backup_encode(const backup_t *b, uint8_t *out, size_t cap);

/* Octets into b: 0, or -EINVAL if they are no backup of this version or
 * their length does not match their count. */
int backup_decode(const uint8_t *in, size_t len, backup_t *b);
