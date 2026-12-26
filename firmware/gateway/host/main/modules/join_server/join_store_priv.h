// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* join_store internals shared by its files (not an API). */

#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "nvs.h"

#define JOIN_STORE_OLD   "nvs"
#define JOIN_STORE_NODES "nodes"

/* The sets' namespaces: the same in both partitions, and the same keys. In
 * "nvs" the registry's holds more than nodes (join_log.c, join_key.c,
 * join_changes.c): only its own keys are touched there. */
#define JOIN_STORE_NS_REGISTRY "join"
#define JOIN_STORE_NS_RECORDS  "joinosc"

/* The partition "nodes" (join_store_part.c): found or registered, and
 * opened. ESP_ERR_NOT_SUPPORTED: no place for it on this flash; another
 * error: what is there cannot be opened. */
esp_err_t join_store_part_open(void);
/* Erased and opened anew. */
esp_err_t join_store_part_wipe(void);

/* Where the nodes are (join_store_move.c). */
enum join_store_at {
	JOIN_STORE_AT_NODES,   /* in their own partition */
	JOIN_STORE_AT_OLD,     /* in "nvs", until the next start */
	JOIN_STORE_AT_WAITING, /* in "nvs", until the image's trial is over */
	JOIN_STORE_AT_DAMAGED, /* in a partition that cannot be opened */
};
/* Finds out, and brings them to "nodes" if they are not there and `trial`
 * is false. A power loss at any moment is finished by the next call.
 * *nodes_ready: "nodes" is open and holds nodes of its own. */
enum join_store_at join_store_settle(bool trial, bool *nodes_ready);
/* While the nodes are served from "nvs" and "nodes" holds earlier ones
 * (join_store_both.c): a set's records, or one node with the record of its
 * join, out of "nodes" as well. */
esp_err_t join_store_both_clear(const char *ns);
esp_err_t join_store_both_gone(const uint8_t eui64[8]);
/* The nodes 0.5.0 took meanwhile, from "nvs" to the ones in "nodes"
 * (join_store_merge.c). */
esp_err_t join_store_merge(void);
#define JOIN_STORE_BLOB_MAX 128U /* the largest record of any version is below 100 */
/* "nodes" is empty and in use from now on: marked. */
esp_err_t join_store_mark(void);
/* The registry's keys, or the records', out of "nvs". */
esp_err_t join_store_old_erase(const char *ns);
