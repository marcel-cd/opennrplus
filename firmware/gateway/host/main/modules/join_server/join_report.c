// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* join_report — see join_report.h. */

#include "join_report.h"
#include "join_priv.h"

#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "pb_encode.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud-uplink_001.pb.h"
#include "cloud/identity.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "join_report";

#define TOPIC "gw/join" /* below tb/<gw>/ */

/* One envelope and buffer for every task, under the lock: the envelope's
 * union is too big for the callers' stacks. The largest report is a node
 * with its key and its join record; 64 octets for what stands
 * around it (the time, the gateway's code, the tags). */
static onrp_cloud_UplinkEnvelope s_env;
static uint8_t s_buf[onrp_cloud_JoinNode_size + 64];
static SemaphoreHandle_t s_lock;

_Static_assert(sizeof(((onrp_cloud_JoinNode *)0)->join_record.bytes) >= ONRP_MEMBER_RECORD_MAX,
	       "JoinNode carries a whole join record");

static void begin(pb_size_t tag)
{
	time_t now = time(NULL);

	s_env = (onrp_cloud_UplinkEnvelope)onrp_cloud_UplinkEnvelope_init_zero;
	s_env.has_ts = true;
	s_env.ts.seconds = (int64_t)now;
	(void)identity_get_code(s_env.gateway_code, sizeof(s_env.gateway_code));
	s_env.which_payload = tag;
}

/* false: not handed over. */
static bool send(void)
{
	pb_ostream_t st = pb_ostream_from_buffer(s_buf, sizeof(s_buf));

	if (!pb_encode(&st, onrp_cloud_UplinkEnvelope_fields, &s_env)) {
		ESP_LOGW(TAG, "encode failed: %s", PB_GET_ERROR(&st));
		return false;
	}
	return mqtt_publish_tb_proto(TOPIC, s_buf, st.bytes_written) == 0;
}

bool join_report_node(join_report_change_t change, const join_registry_entry_t *e)
{
	uint8_t x[32], y[32];
	bool key = change != JOIN_REPORT_REMOVED && join_registry_key(e->eui64, x, y) == ESP_OK;

	if (s_lock == NULL || !mqtt_is_connected()) {
		return false;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	begin(onrp_cloud_UplinkEnvelope_join_node_tag);
	onrp_cloud_JoinNode *n = &s_env.payload.join_node;

	n->change = (onrp_cloud_JoinNode_Change)change;
	memcpy(n->eui64, e->eui64, sizeof(n->eui64));
	if (key) {
		memcpy(n->public_key, x, 32);
		memcpy(&n->public_key[32], y, 32);
	}
	n->long_rd_id = e->long_rd_id;
	n->hw_model = e->hw_model;
	/* How this gateway admitted it; one that came with its record from
	 * the cloud was admitted elsewhere: unspecified. */
	n->how = e->how == JOIN_HOW_CLOUD ? onrp_cloud_JoinNode_How_HOW_UNSPECIFIED
					  : (onrp_cloud_JoinNode_How)e->how;
	if (change != JOIN_REPORT_REMOVED) {
		struct onrp_member_state st;

		/* The newest pair it holds (the cloud's switch waits for all). */
		n->key_index = join_osc_state(e->long_rd_id, &st) && st.hold != ONRP_MEMBER_NONE
				       ? st.hold
				       : 0U;
		/* Its join record, if this gateway has one: the cloud
		 * keeps it for the gateway that serves the node next. */
		n->join_record.size = (pb_size_t)join_osc_export(
			e->long_rd_id, n->join_record.bytes, sizeof(n->join_record.bytes));
	}
	bool sent = send();

	memset(n, 0, sizeof(*n)); /* the record's keys */
	memset(s_buf, 0, sizeof(s_buf));
	xSemaphoreGive(s_lock);
	return sent;
}

void join_report_need(const uint8_t eui64[8], uint32_t long_rd_id)
{
	if (s_lock == NULL || !mqtt_is_connected()) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	begin(onrp_cloud_UplinkEnvelope_join_node_tag);
	onrp_cloud_JoinNode *n = &s_env.payload.join_node;

	n->change = onrp_cloud_JoinNode_Change_CHANGE_NEED;
	memcpy(n->eui64, eui64, sizeof(n->eui64));
	n->long_rd_id = long_rd_id;
	(void)send();
	xSemaphoreGive(s_lock);
}

void join_report_pending(const uint8_t eui64[8], const uint8_t x[32], const uint8_t y[32],
			 uint16_t hw_model)
{
	if (s_lock == NULL || !mqtt_is_connected()) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	begin(onrp_cloud_UplinkEnvelope_join_node_tag);
	onrp_cloud_JoinNode *n = &s_env.payload.join_node;

	n->change = onrp_cloud_JoinNode_Change_CHANGE_PENDING;
	memcpy(n->eui64, eui64, sizeof(n->eui64));
	memcpy(n->public_key, x, 32);
	memcpy(&n->public_key[32], y, 32);
	n->hw_model = hw_model;
	(void)send();
	xSemaphoreGive(s_lock);
}

void join_report_log(const join_log_entry_t *e, uint32_t seq)
{
	static const uint8_t zero[8];

	if (s_lock == NULL || !mqtt_is_connected()) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	begin(onrp_cloud_UplinkEnvelope_join_log_tag);
	onrp_cloud_JoinLogEntry *l = &s_env.payload.join_log;

	l->seq = seq;
	l->t = e->t;
	l->event = (onrp_cloud_JoinLogEntry_Event)e->event;
	if (memcmp(e->eui64, zero, 8) != 0) {
		l->eui64.size = 8;
		memcpy(l->eui64.bytes, e->eui64, 8);
	}
	l->detail = e->detail;
	l->how = (onrp_cloud_JoinNode_How)e->how;
	if (e->event == JOIN_LOG_REFUSED) {
		strncpy(l->reason, join_log_why_str(e->detail), sizeof(l->reason) - 1);
	}
	(void)send();
	xSemaphoreGive(s_lock);
}

static bool sync_node(const join_registry_entry_t *e, void *user)
{
	(void)user;
	(void)join_report_node(JOIN_REPORT_SYNC, e);
	return true;
}

static bool sync_log(const join_log_entry_t *e, uint32_t seq, void *user)
{
	(void)user;
	join_report_log(e, seq);
	return true;
}

/* A broker session (tybus thread): the registry and the log again. */
static void on_connected(const TyBusEvent *ev)
{
	(void)ev;
	join_registry_iter(sync_node, NULL);
	join_log_iter(sync_log, NULL);
	ESP_LOGI(TAG, "registry (%u nodes) and join log to the cloud", join_registry_count());
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, BROKER_EVENT_CONNECTED, NULL, on_connected, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("join_report", kTable, TB_TABLE_ROW_COUNT(kTable),
					     NULL);

esp_err_t join_report_init(void)
{
	s_lock = xSemaphoreCreateMutex();
	if (s_lock == NULL) {
		return ESP_ERR_NO_MEM;
	}
	tyBusSubscribe(&s_sub);
	return ESP_OK;
}
