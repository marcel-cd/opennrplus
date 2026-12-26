// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The nodes' way from the partition "nvs" (firmware up to 0.5.0) into
 * "nodes". Two marks say how far it is:
 *   ready  in "nodes": all records are there, read back and compared;
 *   moved  in "nvs": and they are gone from here.
 *
 *   nodes in "nvs"  ready
 *        yes         no     copy
 *        yes         yes    they come to the ones in "nodes"
 *                           (join_store_merge.c), then they are erased
 *                           here: 0.5.0 ran again and took them since, or
 *                           the power went while the copied ones were
 *                           erased here, and they are the same ones
 *        no          -      nothing to move
 *
 * The next Long RD ID to give, left alone in "nvs", is no node: 0.5.0
 * wrote it, and the nodes are all in "nodes". `moved` says that "nodes"
 * has held the nodes: if it cannot be opened then, it is left as it is.
 *
 * The copy starts by erasing "nodes" (ready goes) and only then takes
 * `moved` away, and nothing leaves "nvs" before `ready` is set: whenever
 * the power goes, one of the two has every record, and the table above
 * says which.
 */

#include <stdio.h>
#include <string.h>

#include "esp_log.h"

#include "join_registry.h"
#include "join_store_priv.h"

static const char *TAG = "join_store";

#define NS_READY  "store"
#define KEY_READY "ready"
#define NS_MOVED  JOIN_STORE_NS_REGISTRY
#define KEY_MOVED "moved"
#define KEY_NEXT  "next"

static const char *const SETS[] = {JOIN_STORE_NS_REGISTRY, JOIN_STORE_NS_RECORDS};

static bool marked(const char *part, const char *ns, const char *key)
{
	nvs_handle_t h;
	uint8_t v = 0;

	if (nvs_open_from_partition(part, ns, NVS_READONLY, &h) == ESP_OK) {
		(void)nvs_get_u8(h, key, &v);
		nvs_close(h);
	}
	return v == 1U;
}

static esp_err_t mark(const char *part, const char *ns, const char *key, bool on)
{
	nvs_handle_t h;
	esp_err_t err = nvs_open_from_partition(part, ns, NVS_READWRITE, &h);

	if (err != ESP_OK) {
		return err;
	}
	err = on ? nvs_set_u8(h, key, 1U) : nvs_erase_key(h, key);
	err = err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
	err = err == ESP_OK ? nvs_commit(h) : err;
	nvs_close(h);
	return err;
}

esp_err_t join_store_mark(void)
{
	return mark(JOIN_STORE_NODES, NS_READY, KEY_READY, true);
}

/* In the registry's namespace: "next" and the slots' keys "n000"…; the
 * records have theirs to themselves. */
static bool is_ours(const char *ns, const char *key)
{
	return strcmp(ns, JOIN_STORE_NS_REGISTRY) != 0 || strcmp(key, KEY_NEXT) == 0 ||
	       (key[0] == 'n' && strlen(key) == 4U && strspn(&key[1], "0123456789") == 3U);
}

/* The next record of a namespace in "nvs"; *it NULL: from the first one
 * on. false: no more (*it is released). */
static bool next_old(const char *ns, nvs_iterator_t *it, nvs_entry_info_t *e)
{
	esp_err_t err = *it == NULL ? nvs_entry_find(JOIN_STORE_OLD, ns, NVS_TYPE_ANY, it)
				    : nvs_entry_next(it);

	for (; err == ESP_OK; err = nvs_entry_next(it)) {
		nvs_entry_info(*it, e);
		if (is_ours(ns, e->key)) {
			return true;
		}
	}
	nvs_release_iterator(*it);
	*it = NULL;
	return false;
}

/* Anything of the join server's left in "nvs"; *nodes: nodes too. */
static bool any_old(bool *nodes)
{
	bool any = false;

	*nodes = false;
	for (size_t i = 0; i < sizeof(SETS) / sizeof(SETS[0]); i++) {
		nvs_iterator_t it = NULL;
		nvs_entry_info_t e;

		while (!*nodes && next_old(SETS[i], &it, &e)) {
			any = true;
			*nodes = strcmp(SETS[i], JOIN_STORE_NS_REGISTRY) == 0 &&
				 strcmp(e.key, KEY_NEXT) != 0;
		}
		nvs_release_iterator(it);
	}
	return any;
}

/* One record as it is in the partition of h. */
struct value {
	bool number;
	uint32_t u32;
	size_t len;
	uint8_t blob[JOIN_STORE_BLOB_MAX];
};

static esp_err_t get(nvs_handle_t h, const nvs_entry_info_t *e, struct value *v)
{
	memset(v, 0, sizeof(*v));
	v->number = e->type == NVS_TYPE_U32;
	v->len = sizeof(v->blob);
	return v->number ? nvs_get_u32(h, e->key, &v->u32)
			 : nvs_get_blob(h, e->key, v->blob, &v->len);
}

/* The records of a namespace into "nodes", each read back. */
static esp_err_t copy_set(const char *ns, unsigned int *n)
{
	nvs_iterator_t it = NULL;
	nvs_entry_info_t e;
	nvs_handle_t from, to;
	struct value v, back;
	esp_err_t err = nvs_open_from_partition(JOIN_STORE_OLD, ns, NVS_READONLY, &from);

	if (err == ESP_ERR_NVS_NOT_FOUND) {
		return ESP_OK; /* no such namespace: nothing in it */
	}
	if (err != ESP_OK) {
		return err;
	}
	err = nvs_open_from_partition(JOIN_STORE_NODES, ns, NVS_READWRITE, &to);
	if (err != ESP_OK) {
		nvs_close(from);
		return err;
	}
	while (err == ESP_OK && next_old(ns, &it, &e)) {
		err = get(from, &e, &v);
		if (err == ESP_OK) {
			err = v.number ? nvs_set_u32(to, e.key, v.u32)
				       : nvs_set_blob(to, e.key, v.blob, v.len);
		}
		err = err == ESP_OK ? nvs_commit(to) : err;
		err = err == ESP_OK ? get(to, &e, &back) : err;
		if (err == ESP_OK && memcmp(&v, &back, sizeof(v)) != 0) {
			err = ESP_ERR_INVALID_CRC;
		}
		*n += err == ESP_OK && !v.number ? 1U : 0U;
	}
	nvs_release_iterator(it);
	memset(&v, 0, sizeof(v)); /* a join's keys */
	memset(&back, 0, sizeof(back));
	nvs_close(to);
	nvs_close(from);
	return err;
}

static esp_err_t copy(void)
{
	unsigned int n = 0;
	esp_err_t err = join_store_part_wipe();

	err = err == ESP_OK ? mark(JOIN_STORE_OLD, NS_MOVED, KEY_MOVED, false) : err;
	for (size_t i = 0; i < sizeof(SETS) / sizeof(SETS[0]) && err == ESP_OK; i++) {
		err = copy_set(SETS[i], &n);
	}
	err = err == ESP_OK ? join_store_mark() : err;
	if (err == ESP_OK) {
		ESP_LOGI(TAG, "%u record(s) of the nodes copied to their own partition", n);
	} else {
		(void)join_store_part_wipe(); /* no half copy, and surely no mark on it */
	}
	return err;
}

esp_err_t join_store_old_erase(const char *ns)
{
	nvs_handle_t h;
	esp_err_t err = nvs_open_from_partition(JOIN_STORE_OLD, ns, NVS_READWRITE, &h);

	if (err != ESP_OK) {
		return err;
	}
	if (strcmp(ns, JOIN_STORE_NS_RECORDS) == 0) {
		err = nvs_erase_all(h);
	} else {
		/* Every slot's key: also a record this firmware does not read. */
		for (unsigned int i = 0; i <= JOIN_REGISTRY_MAX && err == ESP_OK; i++) {
			char key[8];

			(void)snprintf(key, sizeof(key), i < JOIN_REGISTRY_MAX ? "n%03u" : KEY_NEXT, i);
			err = nvs_erase_key(h, key);
			err = err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
		}
	}
	err = err == ESP_OK ? nvs_commit(h) : err;
	nvs_close(h);
	return err;
}

/* "nodes" has them all: out of "nvs", then the mark that they are. */
static void clean(bool old)
{
	esp_err_t err = ESP_OK;

	for (size_t i = 0; i < sizeof(SETS) / sizeof(SETS[0]) && old && err == ESP_OK; i++) {
		err = join_store_old_erase(SETS[i]);
	}
	if (err == ESP_OK && !marked(JOIN_STORE_OLD, NS_MOVED, KEY_MOVED)) {
		err = mark(JOIN_STORE_OLD, NS_MOVED, KEY_MOVED, true);
	}
	if (err != ESP_OK) { /* the next start goes on with it */
		ESP_LOGW(TAG, "the nodes' old records are not all erased: %s", esp_err_to_name(err));
	}
}

/* What NVS says to a content that is not one, or not one it can read: the
 * place was never used, or it is damaged. Any other error (no memory, the
 * flash does not answer) says nothing about the content. */
static bool unreadable(esp_err_t err)
{
	return err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND;
}

enum join_store_at join_store_settle(bool trial, bool *nodes_ready)
{
	esp_err_t err = join_store_part_open();
	bool old, left = any_old(&old), moved = marked(JOIN_STORE_OLD, NS_MOVED, KEY_MOVED);
	bool ready = err == ESP_OK && marked(JOIN_STORE_NODES, NS_READY, KEY_READY);

	*nodes_ready = ready;
	if (err == ESP_ERR_NOT_SUPPORTED) {
		return JOIN_STORE_AT_OLD;
	}
	if (err != ESP_OK && moved) {
		/* The only place with those nodes: never erased without being asked. */
		ESP_LOGE(TAG, "THE NODES' PARTITION CANNOT BE OPENED: %s. It is left as it is; %s",
			 esp_err_to_name(err),
			 old ? "only the nodes that joined an older firmware since are served"
			     : "no node can join or gets new keys here");
		return old ? JOIN_STORE_AT_OLD : JOIN_STORE_AT_DAMAGED;
	}
	if (trial && (!ready || old)) {
		return JOIN_STORE_AT_WAITING; /* the old image may need what is in "nvs" */
	}
	if (err == ESP_OK && !ready && !old && moved) {
		err = join_store_mark(); /* only the mark is lost: the records stay */
	} else if (unreadable(err) || (err == ESP_OK && !ready)) {
		err = copy(); /* nothing of value there: whatever the flash held */
	} else if (err == ESP_OK && old) {
		err = join_store_merge(); /* the same ones again changes nothing */
	}
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "the nodes stay in \"" JOIN_STORE_OLD "\", which has no room for "
			 "many: %s", esp_err_to_name(err));
		return JOIN_STORE_AT_OLD;
	}
	clean(left);
	return JOIN_STORE_AT_NODES;
}
