// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/join_osc.c: a node's join record in the store —
 * written and read back as the join library lays it out; a record an
 * earlier firmware stored (the context as that firmware laid it out, a
 * plain sequence number) read into the gateways' numbers; the record as
 * it is reported to the cloud; another pair under a Key Index. */

#include <stddef.h>
#include <string.h>

#include "check.h"

#include "modules/join_server/join_priv.h"
#include "modules/join_server/join_server.h"
#include "modules/join_server/join_store.h"
#include "modules/net_config/net_config.h"

/* ---- The world around the tested file ---------------------------------- */

static struct {
	char key[16];
	uint8_t blob[128];
	size_t len;
} store[4];
static bool full; /* the store takes nothing more */
static uint32_t long_first; /* this gateway's block of Long RD IDs, 0: none */

static int slot(const char *key)
{
	for (int i = 0; i < 4; i++) {
		if (strcmp(store[i].key, key) == 0) {
			return i;
		}
	}
	return -1;
}

esp_err_t join_store_set(join_store_set_t set, const char *key, const void *value, size_t len)
{
	int i = slot(key) >= 0 ? slot(key) : slot("");

	if (full || set != JOIN_STORE_RECORDS || i < 0 || len > sizeof(store[i].blob)) {
		return ESP_ERR_NO_MEM;
	}
	strcpy(store[i].key, key);
	memcpy(store[i].blob, value, len);
	store[i].len = len;
	return ESP_OK;
}

esp_err_t join_store_get(join_store_set_t set, const char *key, void *out, size_t *len)
{
	int i = slot(key);

	if (set != JOIN_STORE_RECORDS || i < 0) {
		return ESP_ERR_NOT_FOUND;
	}
	if (store[i].len > *len) {
		return ESP_ERR_INVALID_SIZE;
	}
	memcpy(out, store[i].blob, store[i].len);
	*len = store[i].len;
	return ESP_OK;
}

esp_err_t join_store_erase(join_store_set_t set, const char *key)
{
	int i = slot(key);

	if (set != JOIN_STORE_RECORDS || i < 0) {
		return ESP_ERR_NOT_FOUND;
	}
	memset(&store[i], 0, sizeof(store[i]));
	return ESP_OK;
}

void join_store_clear(join_store_set_t set)
{
	if (set == JOIN_STORE_RECORDS) {
		memset(store, 0, sizeof(store));
	}
}

bool net_config_join_get(net_config_join_t *out)
{
	memset(out, 0, sizeof(*out));
	out->long_first = long_first;
	out->long_last = long_first + 0xFF;
	return long_first != 0;
}

/* The registry: two nodes, one of them without a record. */
unsigned int join_registry_count(void)
{
	return 2;
}

void join_registry_iter(join_registry_visit_fn visit, void *user)
{
	static const join_registry_entry_t e[2] = {{.long_rd_id = 0x0302}, {.long_rd_id = 0x0301}};

	for (int i = 0; i < 2 && visit(&e[i], user); i++) {
	}
}

void onrp_oscore_wipe(struct onrp_oscore *o)
{
	memset(o, 0, sizeof(*o));
}

/* ---- The test ---------------------------------------------------------- */

#define N(counter, block) (((uint64_t)(counter) << 8) | (block))

static struct onrp_oscore ctx;

/* A record as the firmware before stored it: version 2 (the Key Index it
 * holds, the one it seals with, the configuration version, the context
 * as laid out in memory), or version 1 (one Key Index, the context). */
static void store_old(const char *key, int ver, uint64_t plain_ssn)
{
	uint8_t b[7 + sizeof(ctx)] = {(uint8_t)ver, 2, 1, 0x0D, 0x0C, 0x0B, 0x0A};
	size_t head = ver == 2 ? 7 : 2;

	ctx.ssn = plain_ssn;
	memcpy(&b[head], &ctx, sizeof(ctx));
	(void)join_store_set(JOIN_STORE_RECORDS, key, b, head + sizeof(ctx));
}

int main(void)
{
	const struct onrp_member_state held = {.hold = 2, .seal = 1, .cfg_version = 7};
	struct onrp_oscore o;
	struct onrp_member_state st;
	uint8_t rec[ONRP_MEMBER_RECORD_MAX], again[ONRP_MEMBER_RECORD_MAX];

	memset(&ctx, 0, sizeof(ctx));
	memset(ctx.sender_key, 0x11, sizeof(ctx.sender_key));
	memset(ctx.recipient_key, 0x22, sizeof(ctx.recipient_key));
	memset(ctx.common_iv, 0x33, sizeof(ctx.common_iv));
	ctx.sender_id[0] = 0x4A;
	ctx.sender_id_len = 1;
	ctx.rx_high = 1;
	ctx.rx_window = 3;
	ctx.rx_any = true;

	CASE("a record written and read back: every field, the number as stored");
	long_first = 0x0300;
	ctx.ssn = N(5, 3);
	CHECK(join_osc_put(0x0301, &ctx, &held) == ESP_OK);
	CHECK(join_osc_take(0x0301, &o, &st) == ESP_OK);
	CHECK(memcmp(&o, &ctx, sizeof(o)) == 0);
	CHECK(st.hold == 2 && st.seal == 1 && st.cfg_version == 7);
	CHECK(join_osc_state(0x0301, &st) && st.cfg_version == 7);
	CHECK(store[slot("o0301")].len == 1 + ONRP_MEMBER_RECORD_LEN);
	CHECK(store[slot("o0301")].blob[0] == 3); /* the record's version in the store */

	CASE("another pair under the index it holds: it holds none, its context stays");
	CHECK(join_server_pair_changes(2) == ESP_OK);
	CHECK(join_osc_take(0x0301, &o, &st) == ESP_OK);
	CHECK(memcmp(&o, &ctx, sizeof(o)) == 0);
	CHECK(st.hold == ONRP_MEMBER_NONE && st.seal == 1 && st.cfg_version == 7);
	uint8_t holds, seals;

	CHECK(join_server_node_keys(0x0301, &holds, &seals) && holds == 0xFF && seals == 1);
	CHECK(!join_server_node_keys(0x0302, &holds, &seals) && holds == 0xFF && seals == 0xFF);

	CASE("a store that takes nothing: said, so that the pair is not stored either");
	full = true;
	CHECK(join_server_pair_changes(3) == ESP_OK); /* no record names it: nothing to write */
	CHECK(join_server_pair_changes(1) != ESP_OK);
	full = false;
	CHECK(join_server_pair_changes(1) == ESP_OK);
	CHECK(join_osc_state(0x0301, &st) && st.seal == ONRP_MEMBER_NONE);
	CHECK(join_osc_put(0x0301, &ctx, &held) == ESP_OK);

	CASE("no record: none read, none reported");
	CHECK(join_osc_take(0x0302, &o, &st) != ESP_OK);
	CHECK(!join_osc_state(0x0302, &st));
	CHECK(join_osc_export(0x0302, rec, sizeof(rec)) == 0);

	CASE("the record as it goes to the cloud: what the join library reads back");
	CHECK(join_osc_export(0x0301, rec, sizeof(rec)) == ONRP_MEMBER_RECORD_LEN);
	CHECK(onrp_member_record_import(rec, ONRP_MEMBER_RECORD_LEN, &o, &st) == 0);
	CHECK(memcmp(&o, &ctx, sizeof(o)) == 0 && st.hold == 2);
	CHECK(join_osc_export(0x0301, rec, ONRP_MEMBER_RECORD_LEN - 1) == 0);

	CASE("a version 2 record: its plain number comes above every number used");
	store_old("o0303", 2, 9); /* 0..8 were used */
	CHECK(join_osc_take(0x0303, &o, &st) == ESP_OK);
	CHECK(o.ssn == N(10, 3));
	CHECK(st.hold == 2 && st.seal == 1 && st.cfg_version == 0x0A0B0C0D);
	CHECK(memcmp(o.sender_key, ctx.sender_key, 16) == 0 && o.rx_window == 3 && o.rx_any);
	CHECK(join_osc_take(0x0303, &o, &st) == ESP_OK && o.ssn == N(10, 3)); /* read again */

	CASE("reported in the gateways' numbers, stored as version 3 with its next update");
	CHECK(join_osc_export(0x0303, rec, sizeof(rec)) == ONRP_MEMBER_RECORD_LEN);
	CHECK(onrp_member_record_import(rec, ONRP_MEMBER_RECORD_LEN, &o, &st) == 0);
	CHECK(o.ssn == N(10, 3));
	o.ssn = N(11, 3); /* the update used N(10, 3) */
	CHECK(join_osc_put(0x0303, &o, &st) == ESP_OK);
	CHECK(store[slot("o0303")].blob[0] == 3);
	CHECK(join_osc_take(0x0303, &o, &st) == ESP_OK && o.ssn == N(11, 3));
	CHECK(st.cfg_version == 0x0A0B0C0D);

	CASE("a version 1 record: one Key Index, held and sealing; no configuration");
	store_old("o0304", 1, 0);
	CHECK(join_osc_take(0x0304, &o, &st) == ESP_OK);
	CHECK(o.ssn == N(1, 3));
	CHECK(st.hold == 2 && st.seal == 2 && st.cfg_version == 0);

	CASE("without a block (no cloud) the numbers are the gateway's all the same");
	long_first = 0;
	CHECK(join_block() == 0);
	CHECK(join_osc_take(0x0304, &o, &st) == ESP_OK && o.ssn == N(1, 0));

	CASE("a record of a version or length this firmware does not know: none");
	store[slot("o0304")].blob[0] = 4;
	CHECK(join_osc_take(0x0304, &o, &st) == ESP_ERR_INVALID_VERSION);
	CHECK(join_osc_export(0x0304, rec, sizeof(rec)) == 0);
	store[slot("o0301")].len -= 1;
	CHECK(join_osc_take(0x0301, &o, &st) == ESP_ERR_INVALID_VERSION);

	CASE("a record of the firmware before with a value no context has: none");
	long_first = 0x0300;
	ctx.sender_id_len = 9; /* an ID longer than a context has room for */
	store_old("o0304", 2, 9);
	CHECK(join_osc_take(0x0304, &o, &st) == ESP_ERR_INVALID_VERSION);
	CHECK(join_osc_export(0x0304, rec, sizeof(rec)) == 0);
	ctx.sender_id_len = 1;
	store_old("o0304", 1, 9);
	CHECK(join_osc_take(0x0304, &o, &st) == ESP_OK);
	/* its flag, an octet there, neither 0 nor 1 */
	store[slot("o0304")].blob[2 + offsetof(struct onrp_oscore, rx_any)] = 7;
	CHECK(join_osc_take(0x0304, &o, &st) == ESP_ERR_INVALID_VERSION);
	CHECK(!join_osc_state(0x0304, &st));

	CASE("removed: gone; cleared: all gone");
	long_first = 0x0300;
	CHECK(join_osc_export(0x0303, rec, sizeof(rec)) == ONRP_MEMBER_RECORD_LEN);
	CHECK(join_osc_export(0x0303, again, sizeof(again)) == ONRP_MEMBER_RECORD_LEN);
	CHECK(memcmp(rec, again, ONRP_MEMBER_RECORD_LEN) == 0);
	join_osc_remove(0x0303);
	CHECK(!join_osc_state(0x0303, &st));
	join_osc_clear();
	CHECK(!join_osc_state(0x0301, &st) && !join_osc_state(0x0304, &st));

	return t_result("t_osc");
}
