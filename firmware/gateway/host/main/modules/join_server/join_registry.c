// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* join_registry — see join_registry.h. */

#include "join_registry.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#include <onrp/join/edhoc.h>

#include "modules/device_roster/device_roster.h"
#include "join_priv.h"
#include "join_store.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "join_registry";

#define KEY_NEXT "next"
#define REC_VER  JOIN_STORE_NODE_VER

typedef join_store_node_t rec_t;

static join_registry_entry_t s_tab[JOIN_REGISTRY_MAX];
static bool s_used[JOIN_REGISTRY_MAX];
static uint32_t s_next = JOIN_REGISTRY_LONG_ID_FIRST;
static SemaphoreHandle_t s_lock;
static atomic_bool s_loaded;
static atomic_uint s_unread; /* records in the store this firmware could not read */

static int slot_of(const uint8_t eui64[8])
{
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		if (s_used[i] && memcmp(s_tab[i].eui64, eui64, 8) == 0) {
			return (int)i;
		}
	}
	return -1;
}

static void entry_from(const rec_t *r, join_registry_entry_t *e)
{
	memset(e, 0, sizeof(*e));
	memcpy(e->eui64, r->eui64, 8);
	(void)onrp_edhoc_fingerprint(r->x, r->y, e->fp);
	e->long_rd_id = r->long_rd_id;
	e->hw_model = r->hw_model;
	e->how = r->how;
}

/* Under the lock, or before any other task. */
static void load(void)
{
	unsigned int n = 0, unread = 0;
	esp_err_t err;

	memset(s_tab, 0, sizeof(s_tab));
	memset(s_used, 0, sizeof(s_used));
	(void)join_store_get_u32(JOIN_STORE_REGISTRY, KEY_NEXT, &s_next);
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		rec_t r;
		size_t len = sizeof(r);
		char key[8];

		join_store_node_key(i, key);
		err = join_store_get(JOIN_STORE_REGISTRY, key, &r, &len);
		if (err == ESP_OK && len == sizeof(r) && r.ver == REC_VER) {
			entry_from(&r, &s_tab[i]);
			s_used[i] = true;
			n++;
		} else if (err != ESP_ERR_NVS_NOT_FOUND) {
			unread++;
		}
	}
	if (unread > 0U) {
		ESP_LOGW(TAG, "%u record(s) this firmware cannot read", unread);
	}
	atomic_store(&s_unread, unread);
	ESP_LOGI(TAG, "%u node(s), next Long RD ID 0x%04x", n, (unsigned int)s_next);
}

esp_err_t join_registry_init(void)
{
	s_lock = xSemaphoreCreateMutex();
	if (s_lock == NULL) {
		return ESP_ERR_NO_MEM;
	}
	join_changes_init();
	load();
	atomic_store(&s_loaded, true);
	return ESP_OK;
}

/* Under the lock: who is in it, and under which Long RD ID. */
static uint32_t members(void)
{
	uint32_t h = 2166136261U; /* FNV-1a */

	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		const uint8_t *p = (const uint8_t *)&s_tab[i].long_rd_id;

		for (unsigned int k = 0; s_used[i] && k < 8U + sizeof(s_tab[i].long_rd_id); k++) {
			h = (h ^ (k < 8U ? s_tab[i].eui64[k] : p[k - 8U])) * 16777619U;
		}
	}
	return h;
}

bool join_registry_settle(void)
{
	bool moved, other;
	uint32_t before;

	if (join_store_wait_ms() == 0U) {
		return false; /* nothing waits to move */
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	before = members();
	moved = join_store_tick();
	if (moved) {
		load(); /* other slots, and maybe more nodes */
	}
	other = moved && members() != before;
	xSemaphoreGive(s_lock);
	if (other) {
		join_changes_bump(); /* the backup lacks them */
	}
	return moved;
}

bool join_registry_heard(const uint8_t eui64[8], uint32_t now_s)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	int slot = slot_of(eui64);

	if (slot >= 0) {
		s_tab[slot].heard_s = now_s > 0U ? now_s : 1U;
	}
	xSemaphoreGive(s_lock);
	return slot >= 0;
}

bool join_registry_find(const uint8_t eui64[8], join_registry_entry_t *out)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	int slot = slot_of(eui64);

	if (slot >= 0) {
		*out = s_tab[slot];
	}
	xSemaphoreGive(s_lock);
	return slot >= 0;
}

struct roster_hit {
	uint32_t id;
	bool hit;
};

static bool roster_visit(const uint8_t eui64[8], uint8_t hw_model, uint32_t long_rd_id,
			 void *user)
{
	struct roster_hit *h = user;

	(void)eui64;
	(void)hw_model;
	h->hit = h->hit || long_rd_id == h->id;
	return !h->hit;
}

/* Under the lock: a node here has this Long RD ID. */
static bool id_here(uint32_t id)
{
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		if (s_used[i] && s_tab[i].long_rd_id == id) {
			return true;
		}
	}
	return false;
}

/* Under the lock: in use by a node here, in the cloud's roster, or the sink. */
static bool id_taken(uint32_t id, uint32_t sink)
{
	struct roster_hit h = {.id = id};

	if (id == sink || id_here(id)) {
		return true;
	}
	device_roster_iter(roster_visit, &h);
	return h.hit;
}

/* Under the lock: the next free Long RD ID, 0 if none — from this
 * gateway's block when the cloud gave one, else its own
 * range. */
static uint32_t draw_id(void)
{
	uint32_t first = JOIN_REGISTRY_LONG_ID_FIRST, last = JOIN_REGISTRY_LONG_ID_LAST;
	net_config_net_t net;
	net_config_join_t join;

	(void)net_config_net_get(&net);
	if (net_config_join_get(&join) && join.long_first != 0U) {
		first = join.long_first;
		last = join.long_last;
	}
	memset(join.key, 0, sizeof(join.key));

	uint32_t id = s_next;

	for (uint32_t i = 0; i < last - first + 1U; i++, id++) {
		if (id < first || id > last) {
			id = first;
		}
		if (!id_taken(id, net.sink_long_rd_id)) {
			s_next = id + 1U;
			(void)join_store_set_u32(JOIN_STORE_REGISTRY, KEY_NEXT, s_next);
			return id;
		}
	}
	return 0;
}

static esp_err_t store(unsigned int slot, const rec_t *r)
{
	char key[8];

	join_store_node_key(slot, key);
	return join_store_set(JOIN_STORE_REGISTRY, key, r, sizeof(*r));
}

esp_err_t join_registry_add(const uint8_t eui64[8], const uint8_t x[32], const uint8_t y[32],
			    uint16_t hw_model, join_how_t how, uint32_t long_rd_id,
			    join_registry_entry_t *out)
{
	rec_t r = {.ver = REC_VER, .long_rd_id = long_rd_id, .hw_model = hw_model, .how = how};
	esp_err_t err = ESP_ERR_NO_MEM;
	int slot = -1;

	memcpy(r.eui64, eui64, 8);
	memcpy(r.x, x, 32);
	memcpy(r.y, y, 32);
	xSemaphoreTake(s_lock, portMAX_DELAY);
	for (unsigned int i = 0; slot < 0 && i < JOIN_REGISTRY_MAX; i++) {
		slot = s_used[i] ? -1 : (int)i;
	}
	/* Its Long RD ID: the one it has (its record came from the cloud, or a
	 * backup names it) unless a node here has that one — the join records
	 * go by it, and one node's would be the other's —, else drawn. */
	if (slot >= 0 && slot_of(eui64) < 0 &&
	    (r.long_rd_id != 0U ? !id_here(r.long_rd_id) : (r.long_rd_id = draw_id()) != 0U) &&
	    (err = store((unsigned int)slot, &r)) == ESP_OK) {
		entry_from(&r, &s_tab[slot]);
		s_used[slot] = true;
		*out = s_tab[slot];
	}
	xSemaphoreGive(s_lock);
	if (err == ESP_OK) {
		join_changes_bump(); /* the backup lacks it, the cloud is told */
		join_removed_let_in(eui64); /* one removed before */
	}
	return err;
}

esp_err_t join_registry_key(const uint8_t eui64[8], uint8_t x[32], uint8_t y[32])
{
	esp_err_t err = ESP_ERR_NOT_FOUND;
	rec_t r;
	size_t len = sizeof(r);
	char key[8];

	xSemaphoreTake(s_lock, portMAX_DELAY);
	int slot = slot_of(eui64);

	if (slot >= 0) {
		join_store_node_key((unsigned int)slot, key);
		err = join_store_get(JOIN_STORE_REGISTRY, key, &r, &len);
	}
	xSemaphoreGive(s_lock);
	if (err == ESP_OK) {
		memcpy(x, r.x, 32);
		memcpy(y, r.y, 32);
	}
	memset(&r, 0, sizeof(r));
	return err;
}

esp_err_t join_registry_set_hw_model(const uint8_t eui64[8], uint16_t hw_model)
{
	esp_err_t err = ESP_ERR_NOT_FOUND;
	rec_t r;
	size_t len = sizeof(r);
	char key[8];

	xSemaphoreTake(s_lock, portMAX_DELAY);
	int slot = slot_of(eui64);

	if (slot >= 0) {
		join_store_node_key((unsigned int)slot, key);
		err = join_store_get(JOIN_STORE_REGISTRY, key, &r, &len);
		if (err == ESP_OK) {
			r.hw_model = hw_model;
			err = store((unsigned int)slot, &r);
		}
		if (err == ESP_OK) {
			s_tab[slot].hw_model = hw_model;
		}
	}
	xSemaphoreGive(s_lock);
	return err;
}

esp_err_t join_registry_remove(const uint8_t eui64[8])
{
	esp_err_t err = ESP_ERR_NOT_FOUND;
	char key[8];

	xSemaphoreTake(s_lock, portMAX_DELAY);
	int slot = slot_of(eui64);

	if (slot >= 0) {
		join_store_node_key((unsigned int)slot, key);
		err = join_store_erase(JOIN_STORE_REGISTRY, key);
		if (err == ESP_OK) {
			join_osc_remove(s_tab[slot].long_rd_id); /* its join's context */
			s_used[slot] = false;
			memset(&s_tab[slot], 0, sizeof(s_tab[slot]));
		}
	}
	xSemaphoreGive(s_lock);
	if (err == ESP_OK) {
		join_changes_bump();
	}
	return err;
}

void join_registry_clear(void)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	join_store_clear(JOIN_STORE_REGISTRY); /* also a record this firmware did not load */
	memset(s_tab, 0, sizeof(s_tab));
	memset(s_used, 0, sizeof(s_used));
	s_next = JOIN_REGISTRY_LONG_ID_FIRST;
	atomic_store(&s_unread, 0U);
	xSemaphoreGive(s_lock);
}

void join_registry_iter(join_registry_visit_fn visit, void *user)
{
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		join_registry_entry_t e;
		bool used;

		xSemaphoreTake(s_lock, portMAX_DELAY);
		used = s_used[i];
		e = s_tab[i];
		xSemaphoreGive(s_lock);
		if (used && !visit(&e, user)) {
			return;
		}
	}
}

unsigned int join_registry_count(void)
{
	unsigned int n = 0;

	if (s_lock == NULL) {
		return 0; /* not up yet */
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		n += s_used[i] ? 1U : 0U;
	}
	xSemaphoreGive(s_lock);
	return n;
}

bool join_registry_is_empty(void)
{
	return atomic_load(&s_loaded) && atomic_load(&s_unread) == 0U &&
	       join_registry_count() == 0U;
}
