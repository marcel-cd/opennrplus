// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* join_registry — see join_registry.h. */

#include "join_registry.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#include <onrp/join/edhoc.h>

#include "modules/device_roster/device_roster.h"
#include "join_priv.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "join_registry";

#define NS       "join"
#define KEY_NEXT "next"
#define REC_VER  1U

/* The record in NVS, key "n<slot>". */
typedef struct __attribute__((packed)) {
	uint8_t ver;
	uint8_t eui64[8];
	uint8_t x[32], y[32];
	uint32_t long_rd_id;
	uint16_t hw_model;
	uint8_t how;
} rec_t;

static join_registry_entry_t s_tab[JOIN_REGISTRY_MAX];
static bool s_used[JOIN_REGISTRY_MAX];
static uint32_t s_next = JOIN_REGISTRY_LONG_ID_FIRST;
static SemaphoreHandle_t s_lock;
static nvs_handle_t s_nvs;

static void slot_key(unsigned int slot, char key[8])
{
	(void)snprintf(key, 8, "n%03u", slot);
}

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

esp_err_t join_registry_init(void)
{
	unsigned int n = 0;
	esp_err_t err;

	s_lock = xSemaphoreCreateMutex();
	if (s_lock == NULL) {
		return ESP_ERR_NO_MEM;
	}
	err = nvs_open(NS, NVS_READWRITE, &s_nvs);
	if (err != ESP_OK) {
		return err;
	}
	join_changes_init();
	(void)nvs_get_u32(s_nvs, KEY_NEXT, &s_next);
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		rec_t r;
		size_t len = sizeof(r);
		char key[8];

		slot_key(i, key);
		if (nvs_get_blob(s_nvs, key, &r, &len) == ESP_OK && len == sizeof(r) &&
		    r.ver == REC_VER) {
			entry_from(&r, &s_tab[i]);
			s_used[i] = true;
			n++;
		}
	}
	ESP_LOGI(TAG, "%u node(s), next Long RD ID 0x%04x", n, (unsigned int)s_next);
	return ESP_OK;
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

/* Under the lock: in use by a node here, in the cloud's roster, or the sink. */
static bool id_taken(uint32_t id, uint32_t sink)
{
	struct roster_hit h = {.id = id};

	if (id == sink) {
		return true;
	}
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		if (s_used[i] && s_tab[i].long_rd_id == id) {
			return true;
		}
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
			(void)nvs_set_u32(s_nvs, KEY_NEXT, s_next);
			return id;
		}
	}
	return 0;
}

static esp_err_t store(unsigned int slot, const rec_t *r)
{
	char key[8];
	esp_err_t err;

	slot_key(slot, key);
	err = nvs_set_blob(s_nvs, key, r, sizeof(*r));
	return err == ESP_OK ? nvs_commit(s_nvs) : err;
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
	/* Its Long RD ID: the one it has (its record came from the cloud), else drawn. */
	if (slot >= 0 && slot_of(eui64) < 0 && (r.long_rd_id != 0U || (r.long_rd_id = draw_id())) &&
	    (err = store((unsigned int)slot, &r)) == ESP_OK) {
		entry_from(&r, &s_tab[slot]);
		s_used[slot] = true;
		*out = s_tab[slot];
	}
	xSemaphoreGive(s_lock);
	if (err == ESP_OK) {
		join_changes_bump(); /* the backup lacks it, the cloud is told */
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
		slot_key((unsigned int)slot, key);
		err = nvs_get_blob(s_nvs, key, &r, &len);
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
		slot_key((unsigned int)slot, key);
		err = nvs_get_blob(s_nvs, key, &r, &len);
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
		slot_key((unsigned int)slot, key);
		err = nvs_erase_key(s_nvs, key);
		if (err == ESP_OK) {
			err = nvs_commit(s_nvs);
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
	char key[8];

	xSemaphoreTake(s_lock, portMAX_DELAY);
	/* Every slot's key: also a record this firmware did not load. */
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		slot_key(i, key);
		(void)nvs_erase_key(s_nvs, key);
	}
	(void)nvs_erase_key(s_nvs, KEY_NEXT);
	(void)nvs_commit(s_nvs);
	memset(s_tab, 0, sizeof(s_tab));
	memset(s_used, 0, sizeof(s_used));
	s_next = JOIN_REGISTRY_LONG_ID_FIRST;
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
