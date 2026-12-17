// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Each joined node's join record (doc/architecture.org
 * K2, C1): the OSCORE context of its join and what the node has — the Key
 * Index of the newest MAC pair it holds, of the one it seals with, the
 * configuration version it runs. NVS namespace "joinosc", key "o<Long RD
 * ID in hex>". Version 3 holds the record as the join library lays it out
 * (<onrp/join/member.h>, format 1: what also travels through the cloud),
 * its sequence number under the gateways' scheme (join_ssn.h). Versions 1
 * and 2 held the context as that firmware laid it out, with a plain
 * sequence number; 1 had one Key Index (held and sealing, no
 * configuration). They are read into the scheme and written as version 3
 * with the node's next update. Written before every message that uses it
 * (the sender's sequence number, RFC 8613 B.1). The keys in it never
 * reach the log.
 */

#include <stdio.h>
#include <string.h>

#include "nvs.h"

#include "join_priv.h"
#include "join_server.h"
#include "join_ssn.h"
#include "modules/net_config/net_config.h"

#define NS      "joinosc"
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

	if (!s_open) {
		return ESP_ERR_INVALID_STATE;
	}
	if (onrp_member_record_export(o, st, r.rec, sizeof(r.rec)) < 0) {
		return ESP_ERR_INVALID_ARG;
	}
	key_of(long_rd_id, key);
	err = nvs_set_blob(s_nvs, key, &r, sizeof(r));
	memset(&r, 0, sizeof(r));
	return err == ESP_OK ? nvs_commit(s_nvs) : err;
}

/* A context from before the gateways' numbers: its plain sequence number
 * into the scheme (join_ssn.h), above every number it used. */
static void from_plain(struct onrp_oscore *o, const uint8_t *osc)
{
	memcpy(o, osc, sizeof(*o));
	o->ssn = join_ssn_from_plain(o->ssn, join_block());
}

esp_err_t join_osc_take(uint32_t long_rd_id, struct onrp_oscore *o,
			struct onrp_member_state *st)
{
	struct onrp_oscore ctx;
	blob_t b;
	size_t len = sizeof(b);
	char key[8];
	esp_err_t err;

	if (!s_open) {
		return ESP_ERR_INVALID_STATE;
	}
	key_of(long_rd_id, key);
	err = nvs_get_blob(s_nvs, key, &b, &len);
	if (err == ESP_OK && len == sizeof(b.r) && b.ver == REC_VER) {
		err = onrp_member_record_import(b.r.rec, sizeof(b.r.rec), &ctx, st) == 0
			      ? ESP_OK
			      : ESP_ERR_INVALID_VERSION;
	} else if (err == ESP_OK && len == sizeof(b.r2) && b.ver == 2U) {
		*st = (struct onrp_member_state){b.r2.hold, b.r2.seal, b.r2.cfg_version};
		from_plain(&ctx, b.r2.osc);
	} else if (err == ESP_OK && len == sizeof(b.r1) && b.ver == 1U) {
		*st = (struct onrp_member_state){b.r1.key_index, b.r1.key_index, 0U};
		from_plain(&ctx, b.r1.osc);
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

bool join_server_node_holds(uint32_t long_rd_id, uint8_t *key_index)
{
	struct onrp_member_state st;

	if (!join_osc_state(long_rd_id, &st)) {
		return false;
	}
	*key_index = st.hold;
	return true;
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
