// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_removed_list — the nodes a person removed at this gateway that its
 * cloud still lists as the network's: the cloud was away, or has not
 * answered yet. While a node is in the list the gateway does not take the
 * cloud's word on it (join_removed.c); it goes once the cloud was told
 * and its roster no longer lists it.
 *
 * Fixed size, never overwritten: a full list takes no further node, and
 * that node is not removed (join_remove()). Plain logic, no ESP-IDF: the
 * caller brings the time and what the roster says; host/test/t_removed.c.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define JOIN_REMOVED_MAX 64U /* half a registry; 770 octets in the flash */

typedef struct {
	uint8_t eui64[8];
	uint32_t long_rd_id; /* the one it had here */
	/* Of this session with the cloud, not stored: */
	bool told;       /* the removal was reported */
	bool listed;     /* the roster had it then, or later */
	uint32_t told_s; /* when */
} join_removed_node_t;

typedef struct {
	join_removed_node_t n[JOIN_REMOVED_MAX];
	unsigned int count;
} join_removed_list_t;

/* In the flash: version (1), count, then per node its EUI-64 and its Long
 * RD ID, little endian. */
#define JOIN_REMOVED_NODE_LEN 12U
#define JOIN_REMOVED_BLOB_MAX (2U + JOIN_REMOVED_MAX * JOIN_REMOVED_NODE_LEN)

/* false: not such a list (*l is empty then). */
bool join_removed_list_load(join_removed_list_t *l, const uint8_t *blob, size_t len);
/* Into blob (JOIN_REMOVED_BLOB_MAX octets); its length. */
size_t join_removed_list_store(const join_removed_list_t *l, uint8_t *blob);

join_removed_node_t *join_removed_list_find(join_removed_list_t *l, const uint8_t eui64[8]);
/* One that is in the list already: its Long RD ID, and the cloud is told
 * anew. false: full. */
bool join_removed_list_add(join_removed_list_t *l, const uint8_t eui64[8], uint32_t long_rd_id);
/* false: not in the list. */
bool join_removed_list_drop(join_removed_list_t *l, const uint8_t eui64[8]);
/* A new session with the cloud: every node is told anew. */
void join_removed_list_session(join_removed_list_t *l);

/* With a session: what is due for a node. */
typedef enum {
	JOIN_REMOVED_WAIT, /* told; the cloud's roster will follow */
	JOIN_REMOVED_TELL, /* report the removal (then join_removed_list_told()) */
	JOIN_REMOVED_GO,   /* the cloud took it: out of the list */
} join_removed_due_t;

/* A roster without the node counts at once if there was one with it when
 * the cloud was told or since, else after JOIN_REMOVED_SURE_S: it may be
 * older than the report, from a time before the cloud knew the node. One
 * that still has it after JOIN_REMOVED_AGAIN_S: told again. */
#define JOIN_REMOVED_SURE_S  30U
#define JOIN_REMOVED_AGAIN_S 300U
join_removed_due_t join_removed_list_due(join_removed_node_t *n, bool listed, uint32_t now_s);
void join_removed_list_told(join_removed_node_t *n, uint32_t now_s);
