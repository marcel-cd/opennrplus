// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * While the nodes are served from "nvs" — a new image on trial, or the two
 * places could not be brought together — and "nodes" holds the ones from
 * before an older firmware ran: what leaves the store leaves "nodes" too.
 * Else a node that was removed, or a whole network that was forgotten,
 * would be back when the two come together (join_store_merge.c). The older
 * firmware never reads "nodes", so an image on trial may change it.
 */

#include <string.h>

#include "join_registry.h"
#include "join_store.h"
#include "join_store_priv.h"

static esp_err_t gone(esp_err_t err)
{
	return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
}

esp_err_t join_store_both_clear(const char *ns)
{
	nvs_handle_t h;
	esp_err_t err = nvs_open_from_partition(JOIN_STORE_NODES, ns, NVS_READWRITE, &h);

	if (err != ESP_OK) {
		return err;
	}
	err = nvs_erase_all(h);
	err = err == ESP_OK ? nvs_commit(h) : err;
	nvs_close(h);
	return err;
}

/* The node's entry in "nodes", whatever slot and Long RD ID it has there,
 * and the record of its join. */
static esp_err_t out(nvs_handle_t nodes, nvs_handle_t records, const uint8_t eui64[8])
{
	esp_err_t err = ESP_OK;

	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX && err == ESP_OK; i++) {
		join_store_node_t n;
		size_t len = sizeof(n);
		char key[JOIN_STORE_KEY_LEN], rkey[JOIN_STORE_KEY_LEN];

		join_store_node_key(i, key);
		if (nvs_get_blob(nodes, key, &n, &len) != ESP_OK || len != sizeof(n) ||
		    n.ver != JOIN_STORE_NODE_VER || memcmp(n.eui64, eui64, 8) != 0) {
			continue;
		}
		join_store_record_key(n.long_rd_id, rkey);
		err = gone(nvs_erase_key(records, rkey));
		err = err == ESP_OK ? gone(nvs_erase_key(nodes, key)) : err;
	}
	err = err == ESP_OK ? nvs_commit(records) : err;
	return err == ESP_OK ? nvs_commit(nodes) : err;
}

esp_err_t join_store_both_gone(const uint8_t eui64[8])
{
	nvs_handle_t nodes, records;
	esp_err_t err = nvs_open_from_partition(JOIN_STORE_NODES, JOIN_STORE_NS_REGISTRY,
						NVS_READWRITE, &nodes);

	if (err != ESP_OK) {
		return err;
	}
	err = nvs_open_from_partition(JOIN_STORE_NODES, JOIN_STORE_NS_RECORDS, NVS_READWRITE,
				      &records);
	if (err == ESP_OK) {
		err = out(nodes, records, eui64);
		nvs_close(records);
	}
	nvs_close(nodes);
	return err;
}
