// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The cloud's roster at the join server: a node the
 * operator released or blocked in the cloud leaves this gateway's
 * registry. Released means: the cloud listed it as joined, and now it
 * does not. A node admitted while the cloud was away is not listed yet
 * and stays — the cloud learns it from the report. Which registered
 * nodes the cloud has listed is kept in RAM; at boot it comes from the
 * roster stored in NVS. Join task only (JOIN_ITEM_ROSTER), but the
 * first pass at init.
 */

#include <string.h>

#include "esp_log.h"

#include "join_log.h"
#include "join_priv.h"
#include "join_registry.h"
#include "join_report.h"
#include "join_server.h"
#include "modules/device_roster/device_roster.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_fleet/slip_fleet.h"

static const char *TAG = "join_roster";

#define WHY_REKEY "a node was removed"

static uint8_t s_listed[JOIN_REGISTRY_MAX][8];
static unsigned int s_n_listed;

static int listed_at(const uint8_t eui64[8])
{
	for (unsigned int i = 0; i < s_n_listed; i++) {
		if (memcmp(s_listed[i], eui64, 8) == 0) {
			return (int)i;
		}
	}
	return -1;
}

static void unlist(const uint8_t eui64[8])
{
	int i = listed_at(eui64);

	if (i >= 0) {
		memmove(s_listed[i], s_listed[i + 1], (s_n_listed - (unsigned int)i - 1U) * 8U);
		s_n_listed--;
	}
}

esp_err_t join_remove(const uint8_t eui64[8], join_removed_t who)
{
	join_registry_entry_t e;
	char eui[17];

	if (!join_registry_find(eui64, &e)) {
		return ESP_ERR_NOT_FOUND;
	}
	/* What must not get lost when the power goes, before the node leaves
	 * the registry: that the cloud's roster does not count for it any
	 * more, and that the network's keys change. */
	esp_err_t err = who == JOIN_REMOVED_HERE ? join_removed_add(eui64, e.long_rd_id) : ESP_OK;

	if (err != ESP_OK) {
		return err;
	}
	net_config_rekey_due(WHY_REKEY);
	err = join_registry_remove(eui64);
	if (err != ESP_OK && join_registry_find(eui64, &e)) {
		join_removed_let_in(eui64); /* still a member */
		return err;
	}
	unlist(eui64);
	join_need_done(eui64); /* nothing asked of the cloud about it any more */
	if (who == JOIN_REMOVED_HERE) {
		/* the cloud's roster drops it for the radio otherwise */
		(void)slip_fleet_send_remove(eui64);
	}
	join_log_add(JOIN_LOG_REMOVED, eui64, who);
	if (who == JOIN_REMOVED_HERE) {
		join_server_post(JOIN_ITEM_WAKE); /* the cloud is told: join_removed.c */
	} else {
		(void)join_report_node(JOIN_REPORT_REMOVED, &e);
	}
	join_eui64_str(eui64, eui);
	ESP_LOGI(TAG, "%s removed (%s; new network keys follow)", eui,
		 who == JOIN_REMOVED_HERE       ? "at the gateway"
		 : who == JOIN_REMOVED_RELEASED ? "released in the cloud"
						: "blocked in the cloud");
	/* K2: removing a node always changes the network keys — the owner's
	 * (a follower's come from it). */
	(void)net_config_rekey_start(WHY_REKEY);
	return ESP_OK;
}

esp_err_t join_server_remove(const uint8_t eui64[8])
{
	return join_remove(eui64, JOIN_REMOVED_HERE);
}

struct drop {
	uint8_t eui64[JOIN_REGISTRY_MAX][8];
	uint8_t who[JOIN_REGISTRY_MAX];
	unsigned int n;
};

/* Note what the cloud says about each registered node; collect the ones
 * to drop (not removed while the registry is being walked). */
static bool visit(const join_registry_entry_t *e, void *user)
{
	struct drop *d = user;
	device_roster_decision_t dec;
	bool blocked = device_roster_decision(e->eui64, &dec) && dec.state == DEVICE_ROSTER_BLOCKED;
	bool listed = listed_at(e->eui64) >= 0;

	if (!blocked && device_roster_joined(e->eui64)) {
		if (!listed && s_n_listed < JOIN_REGISTRY_MAX) {
			memcpy(s_listed[s_n_listed++], e->eui64, 8);
		}
	} else if (d != NULL && (blocked || listed) && d->n < JOIN_REGISTRY_MAX) {
		memcpy(d->eui64[d->n], e->eui64, 8);
		d->who[d->n++] = blocked ? JOIN_REMOVED_BLOCKED : JOIN_REMOVED_RELEASED;
	}
	return true;
}

void join_roster_sync(void)
{
	static struct drop d; /* 1.2 KB: not on the join task's stack */

	d.n = 0;
	join_registry_iter(visit, &d);
	for (unsigned int i = 0; i < d.n; i++) {
		(void)join_remove(d.eui64[i], (join_removed_t)d.who[i]);
	}
}

void join_roster_clear(void)
{
	memset(s_listed, 0, sizeof(s_listed));
	s_n_listed = 0;
}

void join_roster_init(void)
{
	join_roster_sync(); /* the roster from NVS: a block that came before the reset holds */
	ESP_LOGI(TAG, "%u of %u registered node(s) in the cloud's roster", s_n_listed,
		 join_registry_count());
}
