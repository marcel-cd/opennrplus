// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's join record from the cloud (rules K2, C1): the
 * answer to this gateway's question (join_need.c), a JoinCommand's
 * NodeRecord, on the join task. Another gateway's join server admitted
 * the node; with the record this one can send it the network's keys and
 * changes as if it had:
 *   - only for a joined node of the cloud's roster, under the Long RD ID
 *     it has there, and with its public key (K1: a later join is checked
 *     against it);
 *   - "none": the cloud has no record — the node must join again before
 *     it can get changes (said once);
 *   - else the node into the registry (EUI-64, public key, Long RD ID,
 *     hardware model; how: JOIN_HOW_CLOUD) and its record in place of
 *     one this gateway had, its sequence number moved on into this
 *     gateway's numbers (join_ssn.h; RFC 8613 7.2.1, 7.4);
 *   - then the update scan: the node gets what it lacks.
 * Neither the record nor its keys reach the log.
 */

#include <string.h>

#include "esp_log.h"

#include "cloud/identity.h"
#include "join_priv.h"
#include "join_registry.h"
#include "join_ssn.h"

static const char *TAG = "join_import";

struct id_use {
	const uint8_t *eui64;
	uint32_t long_rd_id;
	bool other;
};

static bool id_visit(const join_registry_entry_t *e, void *user)
{
	struct id_use *u = user;

	u->other = e->long_rd_id == u->long_rd_id && memcmp(e->eui64, u->eui64, 8) != 0;
	return !u->other;
}

/* The node in the registry as the cloud has it; an entry with another
 * Long RD ID or key is replaced (its record goes with it). *added: it was
 * not there. */
static esp_err_t register_node(const uint8_t eui64[8], const join_record_t *r, bool *added)
{
	struct id_use u = {.eui64 = eui64, .long_rd_id = r->long_rd_id};
	uint8_t x[32], y[32];
	join_registry_entry_t e;

	*added = false;
	join_registry_iter(id_visit, &u);
	if (u.other) {
		return ESP_ERR_INVALID_STATE; /* the record's NVS key is another node's */
	}
	if (join_registry_find(eui64, &e)) {
		if (e.long_rd_id == r->long_rd_id && join_registry_key(eui64, x, y) == ESP_OK &&
		    memcmp(x, r->public_key, 32) == 0 && memcmp(y, &r->public_key[32], 32) == 0) {
			return ESP_OK;
		}
		(void)join_registry_remove(eui64);
	}
	*added = true;
	return join_registry_add(eui64, r->public_key, &r->public_key[32], r->hw_model,
				 JOIN_HOW_CLOUD, r->long_rd_id, &e);
}

/* The record into the registry and the store, its number moved on. */
static esp_err_t take(const uint8_t eui64[8], const join_record_t *r, struct onrp_oscore *o,
		      const struct onrp_member_state *st)
{
	struct onrp_oscore own;
	struct onrp_member_state own_st;
	/* A record this gateway has for the node may be of the same join: its
	 * own numbers count too. Read before the registry may drop it. */
	bool had = join_osc_take(r->long_rd_id, &own, &own_st) == ESP_OK;
	struct onrp_member_state is = *st;
	esp_err_t err;
	bool added;

	/* A pair it holds and does not seal with yet was handed out in a key
	 * change under way, maybe before that started over: it gets the pair
	 * again, over the one it has. */
	is.hold = is.hold != is.seal ? is.seal : is.hold;
	o->ssn = join_ssn_imported(o->ssn, had ? own.ssn : 0U, join_block());
	onrp_oscore_wipe(&own);
	err = register_node(eui64, r, &added);
	if (err != ESP_OK) {
		return err;
	}
	err = join_osc_put(r->long_rd_id, o, &is);
	if (err != ESP_OK && added) { /* no node without its record */
		(void)join_registry_remove(eui64);
	}
	return err;
}

void join_import(item_t *it)
{
	static const uint8_t no_key[sizeof(it->record.public_key)];
	const join_record_t *r = &it->record;
	struct onrp_oscore o;
	struct onrp_member_state st = {0};
	uint32_t listed = 0;
	char e[17];
	esp_err_t err;

	join_eui64_str(it->eui64, e);
	if (!identity_is_enrolled()) {
		/* It waited in the queue while its cloud was forgotten: that
		 * network's nodes are no longer this gateway's. */
	} else if (join_removed_has(it->eui64)) {
		ESP_LOGW(TAG, "%s was removed at this gateway: its join record is not taken", e);
	} else if (r->none) {
		join_need_none(it->eui64);
	} else if (r->rec_len > sizeof(r->rec) ||
		   onrp_member_record_import(r->rec, r->rec_len, &o, &st) != 0) {
		ESP_LOGW(TAG, "%s: a join record this firmware cannot read: not taken", e);
	} else if (!join_need_roster_id(it->eui64, &listed) || listed != r->long_rd_id) {
		ESP_LOGW(TAG, "%s: a join record for Long RD ID 0x%04x, which the cloud's roster "
			 "does not list it under: refused", e, (unsigned int)r->long_rd_id);
	} else if (memcmp(r->public_key, no_key, sizeof(no_key)) == 0) {
		ESP_LOGW(TAG, "%s: a join record without the node's public key: refused", e);
	} else if ((err = take(it->eui64, r, &o, &st)) != ESP_OK) {
		ESP_LOGW(TAG, "%s: its join record not taken: %s", e,
			 err == ESP_ERR_NO_MEM ? "the registry is full" : esp_err_to_name(err));
	} else {
		ESP_LOGI(TAG, "%s: its join record from the cloud, Long RD ID 0x%04x (it holds Key "
			 "Index %u, seals with %u, settings v%u)", e, (unsigned int)r->long_rd_id,
			 (unsigned)st.hold, (unsigned)st.seal, (unsigned)st.cfg_version);
		join_need_given(it->eui64);
		join_roster_sync(); /* the cloud lists it: noted, so a release takes it out */
		join_update_drop(it->eui64);
		join_update_kick();
	}
	onrp_oscore_wipe(&o);
	memset(it, 0, sizeof(*it)); /* the record's keys */
}
