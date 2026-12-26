// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Firmware 0.5.0 ran again after the nodes had moved to "nodes" and let
 * some join: in "nvs", the only place it knows. They come to the ones in
 * "nodes". Where both have a node, or a Long RD ID, 0.5.0's is the newer
 * one and takes the other's place: its join is the last one the node made.
 *
 * Nothing changes in "nvs", so after a power loss the next start does it
 * once more, to the same end.
 */

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

#include "join_registry.h"
#include "join_store.h"
#include "join_store_priv.h"

static const char *TAG = "join_store";

/* One in "nodes", by its slot. */
struct slot {
	bool used;
	uint8_t eui64[8];
	uint32_t long_rd_id;
};

struct merge {
	nvs_handle_t old_nodes, old_records, nodes, records;
	bool taken[JOIN_REGISTRY_MAX]; /* this slot of "nvs" is done */
	bool has_records; /* "nvs" has records of joins at all */
	struct slot at[JOIN_REGISTRY_MAX];
	unsigned int came, left_out;
};

static esp_err_t gone(esp_err_t err)
{
	return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
}

/* false: none there, or one this firmware cannot read. */
static bool node_get(nvs_handle_t h, unsigned int slot, join_store_node_t *n, esp_err_t *err)
{
	size_t len = sizeof(*n);
	char key[JOIN_STORE_KEY_LEN];

	join_store_node_key(slot, key);
	*err = nvs_get_blob(h, key, n, &len);
	return *err == ESP_OK && len == sizeof(*n) && n->ver == JOIN_STORE_NODE_VER;
}

/* The record of the node's join as "nvs" has it; none there: none here. */
static esp_err_t record(struct merge *m, uint32_t long_rd_id)
{
	uint8_t b[JOIN_STORE_BLOB_MAX];
	size_t len = sizeof(b);
	char key[JOIN_STORE_KEY_LEN];
	esp_err_t err;

	join_store_record_key(long_rd_id, key);
	err = m->has_records ? nvs_get_blob(m->old_records, key, b, &len) : ESP_ERR_NVS_NOT_FOUND;
	err = err == ESP_OK		    ? nvs_set_blob(m->records, key, b, len)
	      : err == ESP_ERR_NVS_NOT_FOUND ? gone(nvs_erase_key(m->records, key))
					     : err;
	memset(b, 0, sizeof(b)); /* the join's keys */
	return err;
}

/* The slot is free again, its node's record gone. */
static esp_err_t clear(struct merge *m, unsigned int slot)
{
	char key[JOIN_STORE_KEY_LEN];
	esp_err_t err;

	join_store_record_key(m->at[slot].long_rd_id, key);
	err = gone(nvs_erase_key(m->records, key));
	if (err == ESP_OK) {
		join_store_node_key(slot, key);
		err = gone(nvs_erase_key(m->nodes, key));
	}
	m->at[slot].used = err != ESP_OK;
	return err;
}

/* *placed false: no room for it (yet). */
static esp_err_t take(struct merge *m, const join_store_node_t *n, bool *placed)
{
	unsigned int to = JOIN_REGISTRY_MAX;
	char key[JOIN_STORE_KEY_LEN];
	esp_err_t err = ESP_OK;

	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX && err == ESP_OK; i++) {
		if (m->at[i].used && (memcmp(m->at[i].eui64, n->eui64, 8) == 0 ||
				      m->at[i].long_rd_id == n->long_rd_id)) {
			err = clear(m, i);
		}
	}
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX && to == JOIN_REGISTRY_MAX; i++) {
		to = m->at[i].used ? to : i;
	}
	*placed = err == ESP_OK && to != JOIN_REGISTRY_MAX;
	if (!*placed) {
		return err;
	}
	err = err == ESP_OK ? record(m, n->long_rd_id) : err;
	if (err == ESP_OK) {
		join_store_node_key(to, key);
		err = nvs_set_blob(m->nodes, key, n, sizeof(*n));
	}
	if (err == ESP_OK) {
		m->at[to] = (struct slot){.used = true, .long_rd_id = n->long_rd_id};
		memcpy(m->at[to].eui64, n->eui64, 8);
		m->came++;
	}
	return err;
}

static esp_err_t all(struct merge *m)
{
	join_store_node_t n;
	esp_err_t err = ESP_OK, got;

	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		if (node_get(m->nodes, i, &n, &got)) {
			m->at[i] = (struct slot){.used = true, .long_rd_id = n.long_rd_id};
			memcpy(m->at[i].eui64, n.eui64, 8);
		} else if (got != ESP_ERR_NVS_NOT_FOUND) {
			m->at[i].used = true; /* not to be read: its place stays its own */
		}
	}
	/* Twice: one that found no room may have it when a later one took
	 * the places of two. Then it is left out: it has to join again. */
	for (unsigned int pass = 0; pass < 2U; pass++) {
		for (unsigned int i = 0; i < JOIN_REGISTRY_MAX && err == ESP_OK; i++) {
			if (m->taken[i]) {
				continue;
			}
			if (node_get(m->old_nodes, i, &n, &got)) {
				err = take(m, &n, &m->taken[i]);
				m->left_out += pass == 1U && !m->taken[i] ? 1U : 0U;
			} else {
				m->taken[i] = true;
				m->left_out += got != ESP_ERR_NVS_NOT_FOUND ? 1U : 0U;
			}
		}
	}
	err = err == ESP_OK ? nvs_commit(m->records) : err;
	return err == ESP_OK ? nvs_commit(m->nodes) : err;
}

/* "nvs" is only read: it may be full. */
static esp_err_t with_old(struct merge *m)
{
	esp_err_t err = nvs_open_from_partition(JOIN_STORE_OLD, JOIN_STORE_NS_REGISTRY,
						NVS_READONLY, &m->old_nodes);

	if (err != ESP_OK) {
		return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err; /* no nodes there */
	}
	err = nvs_open_from_partition(JOIN_STORE_OLD, JOIN_STORE_NS_RECORDS, NVS_READONLY,
				      &m->old_records);
	m->has_records = err == ESP_OK;
	err = m->has_records || err == ESP_ERR_NVS_NOT_FOUND ? all(m) : err;
	if (m->has_records) {
		nvs_close(m->old_records);
	}
	nvs_close(m->old_nodes);
	return err;
}

esp_err_t join_store_merge(void)
{
	struct merge *m = calloc(1, sizeof(*m));
	esp_err_t err;

	if (m == NULL) {
		return ESP_ERR_NO_MEM;
	}
	err = nvs_open_from_partition(JOIN_STORE_NODES, JOIN_STORE_NS_REGISTRY, NVS_READWRITE,
				      &m->nodes);
	if (err == ESP_OK) {
		err = nvs_open_from_partition(JOIN_STORE_NODES, JOIN_STORE_NS_RECORDS,
					      NVS_READWRITE, &m->records);
		if (err == ESP_OK) {
			err = with_old(m);
			nvs_close(m->records);
		}
		nvs_close(m->nodes);
	}
	if (err == ESP_OK) {
		ESP_LOGW(TAG, "%u node(s) from the old place come to the ones here; %u had to "
			 "be left out", m->came, m->left_out);
	}
	free(m);
	return err;
}
