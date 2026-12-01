// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The admission (doc/architecture.md J2), after EDHOC proved the node's
 * key:
 *   - registered with this key: ok again (a rejoin, a lost answer);
 *   - registered with another key: refused, logged (`join remove` first);
 *   - unknown, the Local window open: admitted, the window closes (one
 *     node per window);
 *   - unknown otherwise: refused ("joining closed"), logged.
 * Remote (the operator's approval) and Known (registered beforehand)
 * come with the cloud as policy (plan 3.4). The radio announces joining
 * only while the window is open (`!J`, plan 4.9).
 */

#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#include <onrp/join/edhoc.h>

#include "join_log.h"
#include "join_priv.h"
#include "join_registry.h"
#include "join_report.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_bridge/slip_bridge.h"
#include "modules/slip_fleet/slip_fleet.h"
#include "time_sync/time_sync.h"

static const char *TAG = "join_admit";

/* Configuration by unicast (C1, doc/cloud/cojp.md key 14) until the
 * network configuration carries it. */
#define REPORT_INTERVAL_S 300U

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_window_until_us; /* 0: closed */

void join_eui64_str(const uint8_t eui64[8], char out[17])
{
	static const char hex[] = "0123456789abcdef";

	for (int i = 0; i < 8; i++) {
		out[2 * i] = hex[eui64[i] >> 4];
		out[2 * i + 1] = hex[eui64[i] & 0x0F];
	}
	out[16] = '\0';
}

void join_window_open(uint32_t seconds)
{
	taskENTER_CRITICAL(&s_mux);
	s_window_until_us = esp_timer_get_time() + (int64_t)seconds * 1000000;
	taskEXIT_CRITICAL(&s_mux);
	join_log_add(JOIN_LOG_WINDOW_OPEN, NULL, (int)seconds);
	ESP_LOGI(TAG, "joining open for %u s, one node (Local)", (unsigned int)seconds);
	(void)slip_bridge_send_join(seconds); /* the beacons announce it (4.9) */
}

/* Close; true if it was open. */
static bool window_shut(void)
{
	taskENTER_CRITICAL(&s_mux);
	bool was = s_window_until_us != 0;

	s_window_until_us = 0;
	taskEXIT_CRITICAL(&s_mux);
	return was;
}

void join_window_close(void)
{
	if (window_shut()) {
		join_log_add(JOIN_LOG_WINDOW_CLOSED, NULL, 0);
		ESP_LOGI(TAG, "joining closed");
		(void)slip_bridge_send_join(0);
	}
}

uint32_t join_window_left_s(void)
{
	taskENTER_CRITICAL(&s_mux);
	int64_t left = s_window_until_us - esp_timer_get_time();
	bool open = s_window_until_us != 0;
	taskEXIT_CRITICAL(&s_mux);
	return open && left > 0 ? (uint32_t)((left + 999999) / 1000000) : 0U;
}

void join_window_tick(void)
{
	taskENTER_CRITICAL(&s_mux);
	bool over = s_window_until_us != 0 && esp_timer_get_time() >= s_window_until_us;
	taskEXIT_CRITICAL(&s_mux);
	if (over) {
		join_window_close();
	}
}

/* The window, if open, is used up by this node. */
static bool window_take(void)
{
	taskENTER_CRITICAL(&s_mux);
	bool open = s_window_until_us != 0 && esp_timer_get_time() < s_window_until_us;

	if (open) {
		s_window_until_us = 0;
	}
	taskEXIT_CRITICAL(&s_mux);
	return open;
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
	resp->report_interval_s = REPORT_INTERVAL_S;
	/* the radio names it by its EUI-64 once it comes back with this ID */
	(void)slip_fleet_send_hw_model(e->eui64, (uint8_t)e->hw_model, e->long_rd_id);
}

void join_admit(void *user, const struct onrp_jrc_node *node, struct onrp_cojp_resp *resp)
{
	uint8_t fp[ONRP_EDHOC_FINGERPRINT_LEN];
	join_registry_entry_t e;
	net_config_net_t net;
	char eui[17];

	(void)user;
	join_eui64_str(node->eui64, eui);
	if (!net_config_net_get(&net) || onrp_edhoc_fingerprint(node->x, node->y, fp) != 0) {
		refuse(resp, node->eui64, JOIN_WHY_NO_NETWORK);
		return;
	}
	if (join_registry_find(node->eui64, &e)) {
		if (memcmp(e.fp, fp, sizeof(fp)) != 0) {
			refuse(resp, node->eui64, JOIN_WHY_ANOTHER_KEY);
			return;
		}
		if (node->hw_model != 0U && node->hw_model != e.hw_model &&
		    join_registry_set_hw_model(node->eui64, node->hw_model) == ESP_OK) {
			e.hw_model = node->hw_model;
		}
		join_log_add(JOIN_LOG_REJOINED, node->eui64, 0);
		ESP_LOGI(TAG, "%s joins again, Long RD ID 0x%04x", eui, (unsigned int)e.long_rd_id);
		ok(resp, &e, &net);
		join_report_node(JOIN_REPORT_REJOINED, &e);
		return;
	}
	if (!window_take()) {
		refuse(resp, node->eui64, JOIN_WHY_CLOSED);
		return;
	}
	(void)slip_bridge_send_join(0); /* used up: no more pledges (its join link stays) */
	if (join_registry_add(node->eui64, node->x, node->y, node->hw_model, JOIN_HOW_LOCAL,
			      &e) != ESP_OK) {
		refuse(resp, node->eui64, JOIN_WHY_FULL);
		return;
	}
	join_log_add(JOIN_LOG_ADMITTED, node->eui64, JOIN_HOW_LOCAL);
	ESP_LOGI(TAG, "%s admitted (Local), Long RD ID 0x%04x, hardware model %u, key %02x%02x%02x%02x…",
		 eui, (unsigned int)e.long_rd_id, (unsigned int)e.hw_model, fp[0], fp[1], fp[2],
		 fp[3]);
	ok(resp, &e, &net);
	join_report_node(JOIN_REPORT_ADMITTED, &e);
}
