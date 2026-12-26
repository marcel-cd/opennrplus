// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* NVS and the settings over it, the clock, the timer and the bus as the
 * firmware's files call them in t_keys.c and t_kept_out.c, with the world
 * (keys_world.h) behind them. */

#include "keys_stub.h"

#include <stdio.h>
#include <string.h>

#include "bus/tybus.h"
#include "config/config.h"
#include "esp_timer.h"
#include "keys_world.h"
#include "modules/join_server/join_store.h"
#include "nvs.h"

/* ---- The store: NVS and the settings over it --------------------------- */

static const char *s_ns[8]; /* a handle: its place here, from 1 */

static const char *name(nvs_handle_t h, const char *key)
{
	static char full[32];

	(void)snprintf(full, sizeof(full), "%s/%s", s_ns[h - 1U], key);
	return full;
}

esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *out)
{
	static unsigned int n;

	s_ns[n] = ns;
	*out = ++n;
	return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *value, size_t len)
{
	return stub_flash_set(name(h, key), value, len);
}

static esp_err_t get(const char *key, void *out, size_t cap, size_t *len)
{
	int i = stub_flash_at(key);

	if (i < 0) {
		return ESP_ERR_NVS_NOT_FOUND;
	}
	*len = W->flash[i].len;
	if (W->flash[i].len > cap) {
		return ESP_ERR_INVALID_SIZE;
	}
	memcpy(out, W->flash[i].blob, W->flash[i].len);
	return ESP_OK;
}

static esp_err_t erase(const char *key)
{
	int i = stub_flash_at(key);

	if (i < 0) {
		return ESP_ERR_NVS_NOT_FOUND;
	}
	if (!stub_write()) {
		return ESP_FAIL;
	}
	W->flash[i].used = false;
	return ESP_OK;
}

esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *len)
{
	return get(name(h, key), out, *len, len);
}

esp_err_t nvs_erase_key(nvs_handle_t h, const char *key)
{
	return erase(name(h, key));
}

esp_err_t nvs_erase_all(nvs_handle_t h)
{
	size_t n = strlen(s_ns[h - 1U]);

	for (int i = 0; i < W_FLASH; i++) {
		if (W->flash[i].used && strncmp(W->flash[i].key, s_ns[h - 1U], n) == 0 &&
		    W->flash[i].key[n] == '/') {
			W->flash[i].used = false;
		}
	}
	return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t h)
{
	return ESP_OK;
}

esp_err_t nvs_get_u32(nvs_handle_t h, const char *key, uint32_t *out)
{
	size_t len;

	return get(name(h, key), out, sizeof(*out), &len);
}

esp_err_t nvs_set_u32(nvs_handle_t h, const char *key, uint32_t value)
{
	return stub_flash_set(name(h, key), &value, sizeof(value));
}

/* join_store.c: the nodes' records, in the same flash (t_store.c has the
 * real one). */
static const char *rec(join_store_set_t set, const char *key)
{
	static char full[32];

	(void)snprintf(full, sizeof(full), "nodes%d/%s", (int)set, key);
	return full;
}

esp_err_t join_store_get(join_store_set_t set, const char *key, void *v, size_t *len)
{
	return get(rec(set, key), v, *len, len);
}

esp_err_t join_store_set(join_store_set_t set, const char *key, const void *v, size_t len)
{
	return stub_flash_set(rec(set, key), v, len);
}

esp_err_t join_store_get_u32(join_store_set_t set, const char *key, uint32_t *v)
{
	size_t len;

	return get(rec(set, key), v, sizeof(*v), &len);
}

esp_err_t join_store_set_u32(join_store_set_t set, const char *key, uint32_t v)
{
	return stub_flash_set(rec(set, key), &v, sizeof(v));
}

esp_err_t join_store_erase(join_store_set_t set, const char *key)
{
	return erase(rec(set, key));
}

/* The nodes never move here. */
uint32_t join_store_wait_ms(void)
{
	return 0;
}

bool join_store_tick(void)
{
	return false;
}

void join_store_clear(join_store_set_t set)
{
	size_t n = strlen(rec(set, ""));

	for (int i = 0; i < W_FLASH; i++) {
		if (W->flash[i].used && strncmp(W->flash[i].key, rec(set, ""), n) == 0) {
			W->flash[i].used = false;
		}
	}
}

static const char *cfg(config_key_t key)
{
	static char full[16];

	(void)snprintf(full, sizeof(full), "cfg/%d", (int)key);
	return full;
}

esp_err_t config_get_blob(config_key_t key, void *out, size_t out_size, size_t *written)
{
	return get(cfg(key), out, out_size, written);
}

esp_err_t config_set_blob(config_key_t key, const void *data, size_t len)
{
	return stub_flash_set(cfg(key), data, len);
}

esp_err_t config_get_u32(config_key_t key, uint32_t *out)
{
	size_t len;

	return get(cfg(key), out, sizeof(*out), &len);
}

esp_err_t config_set_u32(config_key_t key, uint32_t value)
{
	return stub_flash_set(cfg(key), &value, sizeof(value));
}

esp_err_t config_erase(config_key_t key)
{
	return erase(cfg(key));
}

/* ---- The clock and the bus --------------------------------------------- */

static int64_t s_now;
static void (*s_timer)(void *arg);
static TyBusSubscriber *s_sub[8];
static int s_n_sub;
static const char *s_ev[32];
static int s_n_ev;

int64_t esp_timer_get_time(void)
{
	return s_now * 1000000;
}

esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out)
{
	s_timer = args->callback;
	*out = NULL;
	return ESP_OK;
}

esp_err_t esp_timer_start_periodic(esp_timer_handle_t timer, uint64_t period_us)
{
	return ESP_OK;
}

void stub_tick(int s)
{
	s_now += s;
	s_timer(NULL);
}

int tyBusSubscribe(TyBusSubscriber *sub)
{
	s_sub[s_n_sub++] = sub;
	return 0;
}

int tyBusPublish(const char *event, void *data, size_t len)
{
	if (s_n_ev < 32) {
		s_ev[s_n_ev++] = event;
	}
	return 0;
}

void stub_bus(void)
{
	for (int i = 0; i < s_n_ev; i++) { /* handling one may add another */
		TyBusEvent ev = {.event = s_ev[i]};

		for (int k = 0; k < s_n_sub; k++) {
			for (size_t r = 0; r < s_sub[k]->tableRowCount; r++) {
				if (s_sub[k]->table[r].event == s_ev[i]) {
					s_sub[k]->table[r].entryAction(&ev);
				}
			}
		}
	}
	s_n_ev = 0;
}
