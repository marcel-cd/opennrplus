// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The admission (doc/architecture.org J2), after EDHOC proved the node's
 * key, in this order:
 *   - blocked by the operator (the cloud's roster): refused;
 *   - registered here with this key: ok again (a rejoin, a lost answer);
 *     with another key: refused (`join remove` first);
 *   - removed at this gateway and the cloud not told yet, or its roster
 *     still lists it: refused, whatever the cloud says of it below; with
 *     the Local window open it is let in as below — a person at the
 *     gateway decided (join_removed.c);
 *   - Known (registered by the lab tool) with this key:
 *     admitted while joining is open, the Local window not used up;
 *   - approved by the operator (Remote) with this key: admitted — the
 *     approval is the decision;
 *   - Known or approved with another key: refused;
 *   - joined in the network (the cloud's roster), no record of its join
 *     here (it lost its network near another gateway than its own): the
 *     cloud is asked for the record and the node asks again — then
 *     registered here, its key checked against the record (join_need.c);
 *     the cloud has none, or the node was removed here: as an unknown
 *     node below;
 *   - unknown, the Local window open: admitted, the window closes (one
 *     node per window);
 *   - unknown, the operator's window open (Remote): pending —
 *     it asks again after join.retry_after_s; reported to the cloud with
 *     its key once per join, the operator approves it there;
 *   - unknown otherwise: refused ("joining closed").
 * Each decision goes to the log (J3) and, as a node, to the cloud — an
 * admission once the Join Response is made (join_joined.c). Before a node
 * hears "ok" its registry entry and the record of its join are in the
 * flash; if they cannot be stored it is refused and nothing is changed.
 */

#include <string.h>
#include <time.h>

#include "esp_log.h"

#include <onrp/join/edhoc.h>

#include "join_log.h"
#include "join_priv.h"
#include "join_registry.h"
#include "join_report.h"
#include "modules/device_roster/device_roster.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_fleet/slip_fleet.h"
#include "time_sync/time_sync.h"

static const char *TAG = "join_admit";

/* Configuration by unicast (C1, doc/cloud/cojp.org key 14): the
 * network's report interval (the NetworkConfig), else the
 * settings file's (firmware/conf/Kconfig.apps). */
#define REPORT_INTERVAL_S ((uint32_t)CONFIG_ONRP_APP_REPORT_INTERVAL_S)

static const char *const HOW[] = {"?", "Local", "Remote", "Known"};

void join_eui64_str(const uint8_t eui64[8], char out[17])
{
	static const char hex[] = "0123456789abcdef";

	for (int i = 0; i < 8; i++) {
		out[2 * i] = hex[eui64[i] >> 4];
		out[2 * i + 1] = hex[eui64[i] & 0x0F];
	}
	out[16] = '\0';
}

static void refuse(struct onrp_cojp_resp *resp, const uint8_t eui64[8], join_log_why_t why)
{
	char e[17];

	/* Unknown: it may be let in later, by a person; blocked: it may not. */
	resp->status = why == JOIN_WHY_CLOSED || why == JOIN_WHY_REMOVED ? ONRP_COJP_UNKNOWN
									 : ONRP_COJP_BLOCKED;
	strncpy(resp->reason, join_log_why_str(why), ONRP_COJP_REASON_MAX);
	join_log_add(JOIN_LOG_REFUSED, eui64, why);
	join_eui64_str(eui64, e);
	ESP_LOGW(TAG, "%s refused: %s", e, resp->reason);
}

/* What it is given, read once for the whole decision: the network, the
 * Key Index of its pair (the one the radio seals with, K2) and the count
 * of pairs that goes with it (net_config_keys_all()). */
struct given {
	net_config_net_t net;
	uint8_t key_index;
	unsigned int pairs;
};

static void ok(struct onrp_cojp_resp *resp, const join_registry_entry_t *e,
	       const struct given *g, join_report_change_t change)
{
	const net_config_net_t *net = &g->net;

	resp->status = ONRP_COJP_OK;
	memcpy(resp->mac_integrity_key, net->key_integrity, sizeof(resp->mac_integrity_key));
	memcpy(resp->mac_cipher_key, net->key_cipher, sizeof(resp->mac_cipher_key));
	resp->network_id = net->network_id;
	resp->long_rd_id = e->long_rd_id;
	resp->issued_at = time_sync_is_synced() ? (uint64_t)time(NULL) : 0U;
	resp->key_index = g->key_index;
	net_config_join_t j;

	resp->report_interval_s = net_config_join_get(&j) && j.report_interval_s != 0U
					  ? j.report_interval_s
					  : REPORT_INTERVAL_S;
	memset(&j, 0, sizeof(j)); /* it held the network's join key */
	/* the radio names it by its EUI-64 once it comes back with this ID */
	(void)slip_fleet_send_hw_model(e->eui64, (uint8_t)e->hw_model, e->long_rd_id);
	join_update_admitted((uint8_t)change);
}

/* A registered node again. */
static void again(const struct onrp_jrc_node *node, const uint8_t fp[], join_registry_entry_t *e,
		  const struct given *g, struct onrp_cojp_resp *resp)
{
	char eui[17];

	if (memcmp(e->fp, fp, sizeof(e->fp)) != 0) {
		refuse(resp, node->eui64, JOIN_WHY_ANOTHER_KEY);
		return;
	}
	if (!join_update_store(e->long_rd_id, node->osc, g->key_index, g->pairs)) {
		refuse(resp, node->eui64, JOIN_WHY_FULL); /* as it was: its old record stays */
		return;
	}
	if (node->hw_model != 0U && node->hw_model != e->hw_model &&
	    join_registry_set_hw_model(node->eui64, node->hw_model) == ESP_OK) {
		e->hw_model = node->hw_model;
	}
	join_log_add(JOIN_LOG_REJOINED, node->eui64, 0);
	join_eui64_str(node->eui64, eui);
	ESP_LOGI(TAG, "%s joins again, Long RD ID 0x%04x", eui, (unsigned int)e->long_rd_id);
	ok(resp, e, g, JOIN_REPORT_REJOINED);
}

/* A new node in the registry, with the record of its join: one without the
 * other would be a node that is in the network and never gets new keys.
 * The Local window is used up by a node that is in, not by a full store. */
static void admit_new(const struct onrp_jrc_node *node, const uint8_t fp[], join_how_t how,
		      const struct given *g, struct onrp_cojp_resp *resp)
{
	bool removed = join_removed_has(node->eui64); /* no more, once it is in */
	join_registry_entry_t e;
	char eui[17];

	if (join_registry_add(node->eui64, node->x, node->y, node->hw_model, how, 0, &e) != ESP_OK) {
		refuse(resp, node->eui64, JOIN_WHY_FULL);
		return;
	}
	if (!join_update_store(e.long_rd_id, node->osc, g->key_index, g->pairs)) {
		if (removed) {
			(void)join_removed_add(node->eui64, e.long_rd_id);
		}
		(void)join_registry_remove(node->eui64);
		refuse(resp, node->eui64, JOIN_WHY_FULL);
		return;
	}
	if (how == JOIN_HOW_LOCAL) {
		(void)join_window_take();
	}
	join_log_add(JOIN_LOG_ADMITTED, node->eui64, how);
	join_eui64_str(node->eui64, eui);
	ESP_LOGI(TAG, "%s admitted (%s), Long RD ID 0x%04x, hardware model %u, key %02x%02x%02x%02x…",
		 eui, HOW[how], (unsigned int)e.long_rd_id, (unsigned int)e.hw_model, fp[0], fp[1],
		 fp[2], fp[3]);
	ok(resp, &e, g, JOIN_REPORT_ADMITTED);
}

/* Known or approved by the cloud. */
static void decided(const struct onrp_jrc_node *node, const uint8_t fp[],
		    const device_roster_decision_t *d, const struct given *g,
		    struct onrp_cojp_resp *resp)
{
	if (!d->has_fp || memcmp(d->fp, fp, sizeof(d->fp)) != 0) {
		refuse(resp, node->eui64, JOIN_WHY_ANOTHER_KEY);
	} else if (d->state == DEVICE_ROSTER_APPROVED) {
		admit_new(node, fp, JOIN_HOW_REMOTE, g, resp);
	} else if (join_window_is_open()) {
		admit_new(node, fp, JOIN_HOW_KNOWN, g, resp);
	} else {
		refuse(resp, node->eui64, JOIN_WHY_CLOSED);
	}
}

/* A member whose join record is at another gateway: it waits for it. */
static void member_waits(const struct onrp_jrc_node *node, struct onrp_cojp_resp *resp)
{
	struct onrp_mac_cfg c;
	char eui[17];

	net_config_cfg(&c);
	resp->status = ONRP_COJP_PENDING;
	resp->retry_after_s = c.join.retry_after_s;
	if (!node->again) {
		join_eui64_str(node->eui64, eui);
		ESP_LOGI(TAG, "%s, a member of the network, waits for its join record from the "
			 "cloud, asks again in %u s", eui, (unsigned int)resp->retry_after_s);
	}
}

/* Unknown, the operator's window open. */
static void pending(const struct onrp_jrc_node *node, const uint8_t fp[],
		    struct onrp_cojp_resp *resp)
{
	struct onrp_mac_cfg c;
	char eui[17];

	net_config_cfg(&c);
	resp->status = ONRP_COJP_PENDING;
	resp->retry_after_s = c.join.retry_after_s;
	if (node->again) {
		return; /* asked again in the same join: said once already */
	}
	join_log_add(JOIN_LOG_PENDING, node->eui64, 0);
	join_report_pending(node->eui64, node->x, node->y, node->hw_model);
	join_eui64_str(node->eui64, eui);
	ESP_LOGI(TAG, "%s waits for the operator (Remote), key %02x%02x%02x%02x…, asks again in %u s",
		 eui, fp[0], fp[1], fp[2], fp[3], (unsigned int)resp->retry_after_s);
}

void join_admit(void *user, const struct onrp_jrc_node *node, struct onrp_cojp_resp *resp)
{
	uint8_t fp[ONRP_EDHOC_FINGERPRINT_LEN];
	device_roster_decision_t d;
	join_registry_entry_t e;
	struct given g;
	net_config_keys_t k;
	uint32_t member_id = 0;

	(void)user;
	_Static_assert(sizeof(fp) == DEVICE_ROSTER_FP_LEN, "the cloud's fingerprint");
	bool have = net_config_keys_all(&g.net, &k, &g.pairs);

	g.key_index = k.seal_index;
	memset(&k, 0, sizeof(k));
	if (!have || onrp_edhoc_fingerprint(node->x, node->y, fp) != 0) {
		refuse(resp, node->eui64, JOIN_WHY_NO_NETWORK);
		return;
	}
	bool has_d = device_roster_decision(node->eui64, &d);
	/* In this order: a node being removed by another task is in one of
	 * the two at any time (join_remove()). */
	bool member = join_registry_find(node->eui64, &e);
	bool removed = join_removed_has(node->eui64);

	if (has_d && d.state == DEVICE_ROSTER_BLOCKED) {
		refuse(resp, node->eui64, JOIN_WHY_BLOCKED);
	} else if (member) {
		again(node, fp, &e, &g, resp);
	} else if (removed && join_window_left_how(JOIN_HOW_LOCAL) == 0U) {
		refuse(resp, node->eui64, JOIN_WHY_REMOVED);
	} else if (has_d) {
		decided(node, fp, &d, &g, resp);
	} else if (!removed && join_need_roster_id(node->eui64, &member_id) &&
		   join_need_member_joins(node->eui64, member_id)) {
		member_waits(node, resp);
	} else if (join_window_left_how(JOIN_HOW_LOCAL) != 0U) {
		admit_new(node, fp, JOIN_HOW_LOCAL, &g, resp);
	} else if (join_window_left_how(JOIN_HOW_REMOTE) != 0U) {
		pending(node, fp, resp);
	} else {
		refuse(resp, node->eui64, JOIN_WHY_CLOSED);
	}
}
