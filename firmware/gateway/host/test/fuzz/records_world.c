// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* See records_world.h: the store, and what else the join server's
 * readers call. */

#include "records_world.h"

#include <string.h>

#include "fuzz_common.h"
#include "modules/device_roster/device_roster.h"
#include "modules/join_server/join_priv.h"
#include "modules/net_config/net_config.h"
#include "nvs.h"

struct r_record r_store[R_RECORDS];
uint32_t r_block_first;

struct r_record *r_find(join_store_set_t set, const char *key)
{
	for (unsigned int i = 0; i < R_RECORDS; i++) {
		if (r_store[i].used && r_store[i].set == set && strcmp(r_store[i].key, key) == 0) {
			return &r_store[i];
		}
	}
	return NULL;
}

esp_err_t join_store_set(join_store_set_t set, const char *key, const void *v, size_t len)
{
	struct r_record *r = r_find(set, key);

	FUZZ_CHECK(strlen(key) < JOIN_STORE_KEY_LEN && len > 0U && len <= R_BLOB);
	for (unsigned int i = 0; r == NULL && i < R_RECORDS; i++) {
		r = r_store[i].used ? NULL : &r_store[i];
	}
	if (r == NULL) {
		return ESP_ERR_NO_MEM; /* full */
	}
	r->used = true;
	r->set = set;
	strlcpy(r->key, key, sizeof(r->key));
	memcpy(r->blob, v, len);
	r->len = len;
	return ESP_OK;
}

esp_err_t join_store_get(join_store_set_t set, const char *key, void *v, size_t *len)
{
	const struct r_record *r = r_find(set, key);

	if (r == NULL) {
		return ESP_ERR_NVS_NOT_FOUND;
	}
	if (r->len > *len) {
		return ESP_ERR_INVALID_SIZE; /* as NVS: longer than the room */
	}
	memcpy(v, r->blob, r->len);
	*len = r->len;
	return ESP_OK;
}

esp_err_t join_store_get_u32(join_store_set_t set, const char *key, uint32_t *v)
{
	size_t len = sizeof(*v);
	uint32_t got;
	esp_err_t err = join_store_get(set, key, &got, &len);

	if (err == ESP_OK && len == sizeof(got)) {
		*v = got;
		return ESP_OK;
	}
	return err == ESP_OK ? ESP_ERR_INVALID_SIZE : err;
}

esp_err_t join_store_set_u32(join_store_set_t set, const char *key, uint32_t v)
{
	return join_store_set(set, key, &v, sizeof(v));
}

esp_err_t join_store_erase(join_store_set_t set, const char *key)
{
	struct r_record *r = r_find(set, key);

	if (r == NULL) {
		return ESP_ERR_NVS_NOT_FOUND;
	}
	memset(r, 0, sizeof(*r));
	return ESP_OK;
}

void join_store_clear(join_store_set_t set)
{
	for (unsigned int i = 0; i < R_RECORDS; i++) {
		if (r_store[i].used && r_store[i].set == set) {
			memset(&r_store[i], 0, sizeof(r_store[i]));
		}
	}
}

uint32_t join_store_wait_ms(void) { return 0; }
bool join_store_tick(void) { return false; }

/* ---- the network, the cloud's roster, the rest of the join server ---- */

bool net_config_net_get(net_config_net_t *out)
{
	memset(out, 0, sizeof(*out));
	out->network_id = 0x5C3A91E7;
	out->sink_long_rd_id = 0x0100; /* in the nodes' own range: never drawn */
	return true;
}

bool net_config_join_get(net_config_join_t *out)
{
	memset(out, 0, sizeof(*out));
	out->long_first = r_block_first;
	out->long_last = r_block_first + 0x0F;
	return r_block_first != 0U;
}

/* The cloud's roster lists one node of another gateway. */
void device_roster_iter(device_roster_visit_fn fn, void *user)
{
	static const uint8_t eui64[8] = {0x02, 0xEE, 0, 0, 0, 0, 0, 0x01};

	(void)fn(eui64, 1, 0x0102, user);
}

void join_changes_init(void) {}
void join_changes_bump(void) {}
void join_removed_let_in(const uint8_t eui64[8]) {}

int onrp_edhoc_fingerprint(const uint8_t x[32], const uint8_t y[32], uint8_t out[16])
{
	memcpy(out, x, 8);
	memcpy(&out[8], y, 8);
	return 0;
}

void onrp_oscore_wipe(struct onrp_oscore *o)
{
	memset(o, 0, sizeof(*o));
}
