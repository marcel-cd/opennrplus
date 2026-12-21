// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The admission (doc/architecture.org J2), after EDHOC proved the node's
 * key, in this order:
 *   - blocked by the operator (the cloud's roster): refused;
 *   - registered here with this key: ok again (a rejoin, a lost answer);
 *     with another key: refused (`join remove` first);
 *   - Known (registered by the lab tool) with this key:
 *     admitted while joining is open, the Local window not used up;
 *   - approved by the operator (Remote) with this key: admitted — the
 *     approval is the decision;
 *   - Known or approved with another key: refused;
 *   - joined in the network (the cloud's roster), no record of its join
 *     here (it lost its network near another gateway than its own): the
 *     cloud is asked for the record and the node asks again — then
 *     registered here, its key checked against the record (join_need.c);
 *     the cloud has none: as an unknown node below;
 *   - unknown, the Local window open: admitted, the window closes (one
 *     node per window);
 *   - unknown, the operator's window open (Remote): pending —
 *     it asks again after join.retry_after_s; reported to the cloud with
 *     its key once per join, the operator approves it there;
 *   - unknown otherwise: refused ("joining closed").
 * Each decision goes to the log (J3) and, as a node, to the cloud — an
 * admission once the record of the join is stored, so its report carries
 * it (join_joined.c).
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

	resp->status = why == JOIN_WHY_CLOSED ? ONRP_COJP_UNKNOWN : ONRP_COJP_BLOCKED;
	strncpy(resp->reason, join_log_why_str(why), ONRP_COJP_REASON_MAX);
	join_log_add(JOIN_LOG_REFUSED, eui64, why);
	join_eui64_str(eui64, e);
	ESP_LOGW(TAG, "%s refused: %s", e, resp->reason);
}

static void ok(struct onrp_cojp_resp *resp, const join_registry_entry_t *e,
	       const net_config_net_t *net)
{
	resp->status = ONRP_COJP_OK;
	memcpy(resp->mac_integrity_key, net->key_integrity, sizeof(resp->mac_integrity_key));
	memcpy(resp->mac_cipher_key, net->key_cipher, sizeof(resp->mac_cipher_key));
	resp->network_id = net->network_id;
	resp->long_rd_id = e->long_rd_id;
	resp->issued_at = time_sync_is_synced() ? (uint64_t)time(NULL) : 0U;
	net_config_keys_t k;

	net_config_keys_get(&k); /* the pair above: the one the radio seals with (K2) */
	resp->key_index = k.seal_index;
	memset(&k, 0, sizeof(k));
	net_config_join_t j;

	resp->report_interval_s = net_config_join_get(&j) && j.report_interval_s != 0U
					  ? j.report_interval_s
					  : REPORT_INTERVAL_S;
	memset(&j, 0, sizeof(j)); /* it held the network's join key */
	/* the radio names it by its EUI-64 once it comes back with this ID */
	(void)slip_fleet_send_hw_model(e->eui64, (uint8_t)e->hw_model, e->long_rd_id);
}

/* A registered node again. */
static void again(const struct onrp_jrc_node *node, const uint8_t fp[], join_registry_entry_t *e,
		  const net_config_net_t *net, struct onrp_cojp_resp *resp)
{
	char eui[17];

	if (memcmp(e->fp, fp, sizeof(e->fp)) != 0) {
		refuse(resp, node->eui64, JOIN_WHY_ANOTHER_KEY);
		return;
	}
	if (node->hw_model != 0U && node->hw_model != e->hw_model &&
	    join_registry_set_hw_model(node->eui64, node->hw_model) == ESP_OK) {
		e->hw_model = node->hw_model;
	}
	join_log_add(JOIN_LOG_REJOINED, node->eui64, 0);
	join_eui64_str(node->eui64, eui);
	ESP_LOGI(TAG, "%s joins again, Long RD ID 0x%04x", eui, (unsigned int)e->long_rd_id);
	ok(resp, e, net);
	join_update_admitted(JOIN_REPORT_REJOINED);
}

/* A new node in the registry. */
static void admit_new(const struct onrp_jrc_node *node, const uint8_t fp[], join_how_t how,
		      const net_config_net_t *net, struct onrp_cojp_resp *resp)
{
	join_registry_entry_t e;
	char eui[17];

	if (join_registry_add(node->eui64, node->x, node->y, node->hw_model, how, 0, &e) != ESP_OK) {
		refuse(resp, node->eui64, JOIN_WHY_FULL);
		return;
	}
	join_log_add(JOIN_LOG_ADMITTED, node->eui64, how);
	join_eui64_str(node->eui64, eui);
	ESP_LOGI(TAG, "%s admitted (%s), Long RD ID 0x%04x, hardware model %u, key %02x%02x%02x%02x…",
		 eui, HOW[how], (unsigned int)e.long_rd_id, (unsigned int)e.hw_model, fp[0], fp[1],
		 fp[2], fp[3]);
	ok(resp, &e, net);
	join_update_admitted(JOIN_REPORT_ADMITTED);
}

/* Known or approved by the cloud. */
static void decided(const struct onrp_jrc_node *node, const uint8_t fp[],
		    const device_roster_decision_t *d, const net_config_net_t *net,
		    struct onrp_cojp_resp *resp)
{
	if (!d->has_fp || memcmp(d->fp, fp, sizeof(d->fp)) != 0) {
		refuse(resp, node->eui64, JOIN_WHY_ANOTHER_KEY);
	} else if (d->state == DEVICE_ROSTER_APPROVED) {
		admit_new(node, fp, JOIN_HOW_REMOTE, net, resp);
	} else if (join_window_is_open()) {
		admit_new(node, fp, JOIN_HOW_KNOWN, net, resp);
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
	net_config_net_t net;
	uint32_t member_id = 0;

	(void)user;
	_Static_assert(sizeof(fp) == DEVICE_ROSTER_FP_LEN, "the cloud's fingerprint");
	if (!net_config_net_get(&net) || onrp_edhoc_fingerprint(node->x, node->y, fp) != 0) {
		refuse(resp, node->eui64, JOIN_WHY_NO_NETWORK);
		return;
	}
	bool has_d = device_roster_decision(node->eui64, &d);

	if (has_d && d.state == DEVICE_ROSTER_BLOCKED) {
		refuse(resp, node->eui64, JOIN_WHY_BLOCKED);
	} else if (join_registry_find(node->eui64, &e)) {
		again(node, fp, &e, &net, resp);
	} else if (has_d) {
		decided(node, fp, &d, &net, resp);
	} else if (join_need_roster_id(node->eui64, &member_id) &&
		   join_need_member_joins(node->eui64, member_id)) {
		member_waits(node, resp);
	} else if (join_window_take()) {
		admit_new(node, fp, JOIN_HOW_LOCAL, &net, resp);
	} else if (join_window_left_how(JOIN_HOW_REMOTE) != 0U) {
		pending(node, fp, resp);
	} else {
		refuse(resp, node->eui64, JOIN_WHY_CLOSED);
	}
}
