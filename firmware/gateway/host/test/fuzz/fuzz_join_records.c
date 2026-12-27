// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The join server's stored records with random input: the registry
 * (modules/join_server/join_registry.c) and the nodes' join records
 * (join_osc.c, with the join library's record) read back from a store in
 * which some records are damaged — gone, cut, of another version, with
 * other octets. The damaged ones may be lost; the others must all be
 * there, and the join server must go on: add a node, remove one, change a
 * key pair.
 *
 * The input: how the gateway stands (1: bit 0 it has a block of Long RD
 * IDs from a cloud), the Long RD ID a backup or a cloud names a further
 * node under (1), then per damage: which record (1), what happens to it
 * (1), and for new octets their place (1), count (1) and the octets. */

#include <string.h>

#include "fuzz_common.h"
#include "modules/join_server/join_priv.h"
#include "modules/join_server/join_registry.h"
#include "modules/join_server/join_server.h"
#include "modules/join_server/join_ssn.h"
#include "modules/join_server/join_store.h"
#include "records_world.h"

#define NODES 6U
#define ID(i) (0x0104U + (i)) /* their Long RD IDs */

static bool s_hurt_node[NODES], s_hurt_record[NODES];
static struct onrp_oscore s_ctx[NODES];

static void eui_of(unsigned int i, uint8_t eui64[8])
{
	memcpy(eui64, (const uint8_t[8]){0x02, 0, 0, 0, 0, 0, 0, (uint8_t)(0x10U + i)}, 8);
}

/* The store as the join server left it: NODES nodes with their records. */
static void honest_store(void)
{
	const struct onrp_member_state st = {.hold = 1, .seal = 1, .cfg_version = 7};

	memset(r_store, 0, sizeof(r_store));
	for (unsigned int i = 0; i < NODES; i++) {
		join_store_node_t n = {.ver = JOIN_STORE_NODE_VER, .long_rd_id = ID(i),
				       .hw_model = (uint16_t)(1U + i), .how = JOIN_HOW_LOCAL};
		struct onrp_oscore *o = &s_ctx[i];
		char key[JOIN_STORE_KEY_LEN];

		eui_of(i, n.eui64);
		memset(n.x, (int)(0x40U + i), sizeof(n.x));
		memset(n.y, (int)(0x60U + i), sizeof(n.y));
		join_store_node_key(i, key);
		FUZZ_CHECK(join_store_set(JOIN_STORE_REGISTRY, key, &n, sizeof(n)) == ESP_OK);
		memset(o, 0, sizeof(*o));
		memset(o->sender_key, (int)(0x11U + i), sizeof(o->sender_key));
		memset(o->recipient_key, (int)(0x22U + i), sizeof(o->recipient_key));
		memset(o->common_iv, 0x33, sizeof(o->common_iv));
		o->sender_id[0] = 0x4A;
		o->sender_id_len = 1;
		o->ssn = ((uint64_t)(5U + i) << 8) | join_block();
		o->rx_high = 1;
		o->rx_window = 3;
		o->rx_any = true;
		FUZZ_CHECK(join_osc_put(ID(i), o, &st) == ESP_OK);
	}
	FUZZ_CHECK(join_store_set_u32(JOIN_STORE_REGISTRY, "next", ID(NODES)) == ESP_OK);
}

/* One damage: a record gone, cut or grown, its first octet (the version)
 * changed, or — not in the registry — octets of it replaced. */
static void damage(struct fuzz_in *in)
{
	unsigned int which = fuzz_u8(in) % (2U * NODES + 1U), i = which % NODES;
	uint8_t how = fuzz_u8(in);
	char key[JOIN_STORE_KEY_LEN];
	struct r_record *r;

	if (which == 2U * NODES) {
		r = r_find(JOIN_STORE_REGISTRY, "next");
	} else if (which < NODES) {
		join_store_node_key(i, key);
		r = r_find(JOIN_STORE_REGISTRY, key);
		s_hurt_node[i] = true;
	} else {
		join_store_record_key(ID(i), key);
		r = r_find(JOIN_STORE_RECORDS, key);
		s_hurt_record[i] = true;
	}
	if (r == NULL) {
		return;
	}
	/* A node's entry in the registry comes back whole or not at all (the
	 * store checks each record's octets); of another length or version it
	 * is a later firmware's. A join record is also read with other
	 * octets: the cloud hands them on, and earlier firmware laid them out
	 * as its compiler did. */
	switch (which < NODES ? how % 3U : how % 4U) {
	case 0:
		memset(r, 0, sizeof(*r));
		break;
	case 1:
		r->len = 1U + fuzz_u8(in) % R_BLOB;
		break;
	case 2:
		r->blob[0] = fuzz_u8(in);
		break;
	default: {
		size_t at = fuzz_u8(in) % R_BLOB;

		(void)fuzz_bytes(in, &r->blob[at], fuzz_u8(in) % (R_BLOB - at + 1U));
		break;
	}
	}
}

/* Every node whose records were left alone is there as it was. */
static void others_there(unsigned int but)
{
	for (unsigned int i = 0; i < NODES; i++) {
		join_registry_entry_t e;
		struct onrp_member_state st;
		struct onrp_oscore o;
		uint8_t eui64[8];

		eui_of(i, eui64);
		if (i != but && !s_hurt_node[i]) {
			FUZZ_CHECK(join_registry_find(eui64, &e) && e.long_rd_id == ID(i) &&
				   e.hw_model == 1U + i);
		}
		if (i != but && !s_hurt_record[i]) {
			FUZZ_CHECK(join_osc_take(ID(i), &o, &st) == ESP_OK);
			FUZZ_CHECK(memcmp(o.sender_key, s_ctx[i].sender_key, 16) == 0 &&
				   o.ssn == s_ctx[i].ssn && st.cfg_version == 7U);
		}
	}
}

/* A record that still reads: written and read again it is the same, and
 * as it goes to the cloud it fits the room. */
static void readable(uint32_t id)
{
	uint8_t rec[ONRP_MEMBER_RECORD_MAX + 1U];
	struct onrp_member_state st, st2;
	struct onrp_oscore o, o2;

	rec[ONRP_MEMBER_RECORD_MAX] = 0xA5;
	FUZZ_CHECK(join_osc_export(id, rec, ONRP_MEMBER_RECORD_MAX) <= ONRP_MEMBER_RECORD_MAX);
	FUZZ_CHECK(rec[ONRP_MEMBER_RECORD_MAX] == 0xA5);
	if (join_osc_take(id, &o, &st) != ESP_OK) {
		return;
	}
	if (join_osc_put(id, &o, &st) == ESP_OK) {
		FUZZ_CHECK(join_osc_take(id, &o2, &st2) == ESP_OK && o2.ssn == o.ssn &&
			   st2.hold == st.hold && st2.seal == st.seal &&
			   st2.cfg_version == st.cfg_version &&
			   memcmp(o2.sender_key, o.sender_key, sizeof(o.sender_key)) == 0);
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size};
	uint8_t how = fuzz_u8(&in), eui64[8] = {0x02, 0xAA, 0, 0, 0, 0, 0, 0x01}, key[32] = {7};
	uint8_t named[8] = {0x02, 0xBB, 0, 0, 0, 0, 0, 0x01};
	uint32_t id = 0x0100U + fuzz_u8(&in) % 16U;
	join_registry_entry_t e;
	unsigned int n = 0, hurt = 0;

	r_block_first = (how & 1U) != 0U ? 0x0100U : 0U;
	join_osc_init();
	memset(s_hurt_node, 0, sizeof(s_hurt_node));
	memset(s_hurt_record, 0, sizeof(s_hurt_record));
	/* The registry keeps the Long RD ID it draws next when the stored one
	 * does not read, here from the input before. A start on a store that
	 * holds nothing but the first ID puts it where a new gateway has it. */
	memset(r_store, 0, sizeof(r_store));
	FUZZ_CHECK(join_store_set_u32(JOIN_STORE_REGISTRY, "next", JOIN_REGISTRY_LONG_ID_FIRST) ==
		   ESP_OK);
	FUZZ_CHECK(join_registry_init() == ESP_OK && join_registry_count() == 0U);
	honest_store();
	while (in.left > 0U && n++ < 16U) {
		damage(&in);
	}
	/* A start of the gateway. */
	FUZZ_CHECK(join_registry_init() == ESP_OK);
	for (unsigned int i = 0; i < NODES; i++) {
		hurt += s_hurt_node[i] ? 1U : 0U;
		readable(ID(i));
	}
	FUZZ_CHECK(join_registry_count() >= NODES - hurt && join_registry_count() <= NODES);
	others_there(NODES);
	/* It goes on. A new node gets a Long RD ID that no node here has,
	 * nor the sink, nor a node in the cloud's roster. */
	if (join_registry_add(eui64, key, key, 9, JOIN_HOW_LOCAL, 0, &e) == ESP_OK) {
		FUZZ_CHECK(e.long_rd_id != 0x0100U && e.long_rd_id != 0x0102U);
		FUZZ_CHECK(e.long_rd_id >= JOIN_REGISTRY_LONG_ID_FIRST &&
			   e.long_rd_id <= JOIN_REGISTRY_LONG_ID_LAST);
		for (unsigned int i = 0; i < NODES; i++) {
			FUZZ_CHECK(s_hurt_node[i] || e.long_rd_id != ID(i));
		}
	}
	/* A node named under a Long RD ID that a node here has is not taken:
	 * the two would share one join record, and removing one would take
	 * the other's. */
	if (join_registry_add(named, key, key, 9, JOIN_HOW_CLOUD, id, &e) == ESP_OK) {
		for (unsigned int i = 0; i < NODES; i++) {
			FUZZ_CHECK(s_hurt_node[i] || id != ID(i));
			/* A record left under its ID is its own from now on. */
			s_hurt_record[i] = s_hurt_record[i] || id == ID(i);
		}
		FUZZ_CHECK(join_registry_remove(named) == ESP_OK);
	}
	others_there(NODES);
	(void)join_server_pair_changes(how >> 6);
	for (unsigned int i = 0; i < NODES; i++) {
		struct onrp_member_state st;

		/* Another pair under a Key Index: no record of a node in the
		 * registry names it any more. */
		if (join_osc_state(ID(i), &st) && !s_hurt_record[i] && !s_hurt_node[i] &&
		    (how >> 6) == 1U) {
			FUZZ_CHECK(st.hold == ONRP_MEMBER_NONE && st.seal == ONRP_MEMBER_NONE);
		}
	}
	eui_of((how >> 1) % NODES, eui64);
	(void)join_registry_remove(eui64);
	FUZZ_CHECK(!join_registry_find(eui64, &e));
	others_there((how >> 1) % NODES);
	return 0;
}
