// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Each joined node's OSCORE context of its join and what it has (plan
 * 5.5, 4.5d-3; doc/architecture.org K2, C1): the Key Index of the newest
 * MAC pair it holds, of the one it seals with, the configuration version
 * it runs. NVS namespace "joinosc", key "o<Long RD ID in hex>", the
 * context as this firmware lays it out (only the host reads it back);
 * version 1 had one Key Index (held and sealing, no configuration).
 * Written before every message that uses it (the sender's sequence
 * number, RFC 8613 B.1). The keys in it never reach the log.
 */

#include <stdio.h>
#include <string.h>

#include "nvs.h"

#include "join_priv.h"

#define NS      "joinosc"
#define REC_VER 2U

typedef struct __attribute__((packed)) {
	uint8_t ver;
	uint8_t hold;
	uint8_t seal;
	uint32_t cfg_version;
	uint8_t osc[sizeof(struct onrp_oscore)];
} rec_t;

/* Version 1: one Key Index. */
typedef struct __attribute__((packed)) {
	uint8_t ver;
	uint8_t key_index;
	uint8_t osc[sizeof(struct onrp_oscore)];
} rec1_t;

static nvs_handle_t s_nvs;
static bool s_open;

static void key_of(uint32_t long_rd_id, char key[8])
{
	(void)snprintf(key, 8, "o%04x", (unsigned int)(long_rd_id & 0xFFFFU));
}

esp_err_t join_osc_init(void)
{
	esp_err_t err = nvs_open(NS, NVS_READWRITE, &s_nvs);

	s_open = err == ESP_OK;
	return err;
}

esp_err_t join_osc_put(uint32_t long_rd_id, const struct onrp_oscore *o,
		       const struct onrp_member_state *st)
{
	static rec_t r; /* the join task's */
	char key[8];
	esp_err_t err;

	if (!s_open) {
		return ESP_ERR_INVALID_STATE;
	}
	r.ver = REC_VER;
	r.hold = st->hold;
	r.seal = st->seal;
	r.cfg_version = st->cfg_version;
	memcpy(r.osc, o, sizeof(r.osc));
	key_of(long_rd_id, key);
	err = nvs_set_blob(s_nvs, key, &r, sizeof(r));
	memset(&r, 0, sizeof(r));
	return err == ESP_OK ? nvs_commit(s_nvs) : err;
}

esp_err_t join_osc_take(uint32_t long_rd_id, struct onrp_oscore *o,
			struct onrp_member_state *st)
{
	static union {
		rec_t r;
		rec1_t r1;
	} u;
	size_t len = sizeof(u);
	char key[8];
	esp_err_t err;

	if (!s_open) {
		return ESP_ERR_INVALID_STATE;
	}
	key_of(long_rd_id, key);
	err = nvs_get_blob(s_nvs, key, &u, &len);
	if (err == ESP_OK && len == sizeof(u.r) && u.r.ver == REC_VER) {
		*st = (struct onrp_member_state){u.r.hold, u.r.seal, u.r.cfg_version};
		if (o != NULL) {
			memcpy(o, u.r.osc, sizeof(*o));
		}
	} else if (err == ESP_OK && len == sizeof(u.r1) && u.r1.ver == 1U) {
		*st = (struct onrp_member_state){u.r1.key_index, u.r1.key_index, 0U};
		if (o != NULL) {
			memcpy(o, u.r1.osc, sizeof(*o));
		}
	} else if (err == ESP_OK) {
		err = ESP_ERR_INVALID_VERSION;
	}
	memset(&u, 0, sizeof(u));
	return err;
}

bool join_osc_state(uint32_t long_rd_id, struct onrp_member_state *st)
{
	return join_osc_take(long_rd_id, NULL, st) == ESP_OK;
}

void join_osc_remove(uint32_t long_rd_id)
{
	char key[8];

	if (s_open) {
		key_of(long_rd_id, key);
		if (nvs_erase_key(s_nvs, key) == ESP_OK) {
			(void)nvs_commit(s_nvs);
		}
	}
}

void join_osc_clear(void)
{
	/* The namespace holds nothing else. */
	if (s_open && nvs_erase_all(s_nvs) == ESP_OK) {
		(void)nvs_commit(s_nvs);
	}
}
