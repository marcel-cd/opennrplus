// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Each joined node's join record (doc/architecture.org
 * K2, C1): the OSCORE context of its join and what the node has — the Key
 * Index of the newest MAC pair it holds, of the one it seals with, the
 * configuration version it runs. In the store (join_store.h), key "o<Long
 * RD ID in hex>". Version 3 holds the record as the join library lays it out
 * (<onrp/join/member.h>, format 1: what also travels through the cloud),
 * its sequence number under the gateways' scheme (join_ssn.h). Versions 1
 * and 2 held the context as that firmware laid it out, with a plain
 * sequence number; 1 had one Key Index (held and sealing, no
 * configuration). They are read into the scheme and written as version 3
 * with the node's next update. Written before every message that uses it
 * (the sender's sequence number, RFC 8613 B.1). The keys in it never
 * reach the log.
 */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "join_priv.h"
#include "join_server.h"
#include "join_ssn.h"
#include "join_store.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "join_osc";

#define REC_VER 3U

typedef struct __attribute__((packed)) {
	uint8_t ver;
	uint8_t rec[ONRP_MEMBER_RECORD_LEN];
} rec_t;

/* Version 2: the context as the firmware laid it out. */
typedef struct __attribute__((packed)) {
	uint8_t ver;
	uint8_t hold;
	uint8_t seal;
	uint32_t cfg_version;
	uint8_t osc[sizeof(struct onrp_oscore)];
} rec2_t;

/* Version 1: one Key Index. */
typedef struct __attribute__((packed)) {
	uint8_t ver;
	uint8_t key_index;
	uint8_t osc[sizeof(struct onrp_oscore)];
} rec1_t;

/* Any of them: on the caller's stack (the join task, a report's task). */
typedef union {
	uint8_t ver;
	rec_t r;
	rec2_t r2;
	rec1_t r1;
} blob_t;

/* A record read, changed and written back in one go (join_osc_lock()). */
static SemaphoreHandle_t s_mu;
static StaticSemaphore_t s_mu_mem;

void join_osc_init(void)
{
	s_mu = xSemaphoreCreateRecursiveMutexStatic(&s_mu_mem);
}

void join_osc_lock(void)
{
	if (s_mu != NULL) {
		(void)xSemaphoreTakeRecursive(s_mu, portMAX_DELAY);
	}
}

void join_osc_unlock(void)
{
	if (s_mu != NULL) {
		(void)xSemaphoreGiveRecursive(s_mu);
	}
}

uint8_t join_block(void)
{
	net_config_join_t j;
	uint8_t block = net_config_join_get(&j) ? join_ssn_block(j.long_first) : 0U;

	memset(&j, 0, sizeof(j)); /* it held the network's join key */
	return block;
}

esp_err_t join_osc_put(uint32_t long_rd_id, const struct onrp_oscore *o,
		       const struct onrp_member_state *st)
{
	rec_t r = {.ver = REC_VER};
	char key[8];
	esp_err_t err;

	if (onrp_member_record_export(o, st, r.rec, sizeof(r.rec)) < 0) {
		return ESP_ERR_INVALID_ARG;
	}
	join_store_record_key(long_rd_id, key);
	join_osc_lock();
	err = join_store_set(JOIN_STORE_RECORDS, key, &r, sizeof(r));
	join_osc_unlock();
	memset(&r, 0, sizeof(r));
	return err;
}

/* A context from before the gateways' numbers: its plain sequence number
 * into the scheme (join_ssn.h), above every number it used. It lies in
 * the record as that firmware's compiler laid it out, so what it holds is
 * checked as the join library checks a record of today: a flag that is
 * neither 0 nor 1, an ID longer than a context has room for or a number
 * beyond the last one make it none (false; *o and *st are then no use). */
static bool from_plain(struct onrp_oscore *o, struct onrp_member_state *st, const uint8_t *osc)
{
	uint8_t any = osc[offsetof(struct onrp_oscore, rx_any)];
	uint8_t rec[ONRP_MEMBER_RECORD_LEN];
	bool ok;

	memcpy(o, osc, sizeof(*o));
	o->rx_any = any != 0U; /* written from the octet: never read as a flag before */
	o->ssn = join_ssn_from_plain(o->ssn, join_block());
	ok = any <= 1U && onrp_member_record_export(o, st, rec, sizeof(rec)) > 0 &&
	     onrp_member_record_import(rec, sizeof(rec), o, st) == 0;
	memset(rec, 0, sizeof(rec));
	return ok;
}

esp_err_t join_osc_take(uint32_t long_rd_id, struct onrp_oscore *o,
			struct onrp_member_state *st)
{
	struct onrp_oscore ctx;
	blob_t b;
	size_t len = sizeof(b);
	char key[8];
	esp_err_t err;

	join_store_record_key(long_rd_id, key);
	err = join_store_get(JOIN_STORE_RECORDS, key, &b, &len);
	if (err == ESP_OK && len == sizeof(b.r) && b.ver == REC_VER) {
		err = onrp_member_record_import(b.r.rec, sizeof(b.r.rec), &ctx, st) == 0
			      ? ESP_OK
			      : ESP_ERR_INVALID_VERSION;
	} else if (err == ESP_OK && len == sizeof(b.r2) && b.ver == 2U) {
		*st = (struct onrp_member_state){b.r2.hold, b.r2.seal, b.r2.cfg_version};
		err = from_plain(&ctx, st, b.r2.osc) ? ESP_OK : ESP_ERR_INVALID_VERSION;
	} else if (err == ESP_OK && len == sizeof(b.r1) && b.ver == 1U) {
		*st = (struct onrp_member_state){b.r1.key_index, b.r1.key_index, 0U};
		err = from_plain(&ctx, st, b.r1.osc) ? ESP_OK : ESP_ERR_INVALID_VERSION;
	} else if (err == ESP_OK) {
		err = ESP_ERR_INVALID_VERSION;
	}
	if (err == ESP_OK && o != NULL) {
		*o = ctx;
	}
	onrp_oscore_wipe(&ctx);
	memset(&b, 0, sizeof(b));
	return err;
}

bool join_osc_state(uint32_t long_rd_id, struct onrp_member_state *st)
{
	return join_osc_take(long_rd_id, NULL, st) == ESP_OK;
}

bool join_server_node_keys(uint32_t long_rd_id, uint8_t *holds, uint8_t *seals)
{
	struct onrp_member_state st;
	bool have = join_osc_state(long_rd_id, &st);

	*holds = have ? st.hold : ONRP_MEMBER_NONE;
	*seals = have ? st.seal : ONRP_MEMBER_NONE;
	return have;
}

struct forget {
	uint8_t key_index;
	esp_err_t err;
};

static bool forget_visit(const join_registry_entry_t *e, void *user)
{
	struct forget *f = user;
	struct onrp_oscore o;
	struct onrp_member_state st;

	join_osc_lock();
	if (join_osc_take(e->long_rd_id, &o, &st) == ESP_OK &&
	    onrp_member_forget(&st, f->key_index)) {
		f->err = join_osc_put(e->long_rd_id, &o, &st);
	}
	join_osc_unlock();
	onrp_oscore_wipe(&o);
	return f->err == ESP_OK;
}

esp_err_t join_server_pair_changes(uint8_t key_index)
{
	struct forget f = {.key_index = key_index, .err = ESP_OK};

	if (join_registry_count() > 0U) { /* 0 also before the join server is up */
		join_registry_iter(forget_visit, &f);
	}
	if (f.err != ESP_OK) {
		ESP_LOGE(TAG, "a node's record not stored (%s): no new keys under Key Index %u",
			 esp_err_to_name(f.err), (unsigned)key_index);
	}
	return f.err;
}

size_t join_osc_export(uint32_t long_rd_id, uint8_t *out, size_t cap)
{
	struct onrp_oscore o;
	struct onrp_member_state st;
	int n = join_osc_take(long_rd_id, &o, &st) == ESP_OK
			? onrp_member_record_export(&o, &st, out, cap)
			: 0;

	onrp_oscore_wipe(&o);
	return n > 0 ? (size_t)n : 0U;
}

void join_osc_remove(uint32_t long_rd_id)
{
	char key[8];

	join_store_record_key(long_rd_id, key);
	join_osc_lock();
	(void)join_store_erase(JOIN_STORE_RECORDS, key);
	join_osc_unlock();
}

void join_osc_clear(void)
{
	join_osc_lock();
	join_store_clear(JOIN_STORE_RECORDS);
	join_osc_unlock();
}
