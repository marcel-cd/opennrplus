// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mqtt_sub.c
 * @brief  Downlink subscriptions and the reassembly of long messages.
 *
 * Subscriptions are registered as a suffix below `tb/<gateway>/` and
 * expanded with the current client ID — at registration and again on
 * every connect (another cloud gives another code and the client is
 * rebuilt).
 *
 * esp-mqtt hands a message longer than its buffer (1 KB) over in pieces:
 * one MQTT_EVENT_DATA each, the topic only in the first, with
 * current_data_offset and total_data_len (plan 3.4e). A message in one
 * piece goes to its handler as before; a longer one is joined in a heap
 * buffer of its size (at most CONFIG_ONRP_MQTT_RX_MAX; no static buffer:
 * the ESP32 has no PSRAM) and handed over whole. Pieces arrive in order
 * on the esp-mqtt task, one message at a time. A subscription by pieces
 * (mqtt_subscribe_tb_pieces, plan 7.1c) gets each piece as it comes,
 * joined nowhere.
 */
#include "mqtt.h"
#include "mqtt_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>

#include "esp_log.h"

static const char *TAG = "mqtt";

/* Every module with a downlink registers one (cojp, roster, network,
 * join command, node commands, …); 16 leave headroom. */
#define MAX_SUBS      16
#define SUB_TOPIC_MAX 96

typedef struct {
	const char         *suffix;
	char                topic[SUB_TOPIC_MAX]; /* expanded filter */
	int                 qos;
	mqtt_data_handler_t  handler;
	mqtt_piece_handler_t piece; /* by pieces: handler is NULL */
	void                *user;
} sub_slot_t;

static sub_slot_t s_subs[MAX_SUBS];
static int        s_sub_count;

/* The message being joined. */
static struct {
	const sub_slot_t *slot;   /* NULL: none (or the rest is skipped) */
	char              topic[128];
	size_t            topic_len;
	uint8_t          *buf;
	size_t            total;
	size_t            got;
} s_rx;

static bool expand_sub(sub_slot_t *s)
{
	const char *id = mqtt_priv_client_id();
	int n = snprintf(s->topic, sizeof(s->topic), "tb/%s/%s", id, s->suffix);

	if (n < 0 || n >= (int)sizeof(s->topic) || id[0] == '\0') {
		ESP_LOGE(TAG, "can't build topic tb/%s/%s", id, s->suffix);
		s->topic[0] = '\0';
		return false;
	}
	return true;
}

void mqtt_sub_resubscribe_all(void)
{
	esp_mqtt_client_handle_t c = mqtt_priv_client();

	if (!c) return;
	for (int i = 0; i < s_sub_count; i++) {
		sub_slot_t *s = &s_subs[i];
		if (!expand_sub(s)) continue;
		int msg_id = esp_mqtt_client_subscribe(c, s->topic, s->qos);
		if (msg_id < 0) {
			ESP_LOGW(TAG, "subscribe(%s) failed", s->topic);
		} else {
			ESP_LOGI(TAG, "subscribed to %s (qos=%d, msg_id=%d)",
			         s->topic, s->qos, msg_id);
		}
	}
}

/* An MQTT topic filter (`+` one level, `#` the rest, only at the end)
 * against a topic that is not NUL-terminated. */
static bool topic_filter_match(const char *filter, const char *topic, size_t topic_len)
{
	size_t fi = 0;
	size_t ti = 0;

	while (filter[fi] != '\0' && ti < topic_len) {
		if (filter[fi] == '+') {
			fi++;
			while (ti < topic_len && topic[ti] != '/') ti++;
		} else if (filter[fi] == '#') {
			return filter[fi + 1] == '\0';
		} else {
			if (filter[fi] != topic[ti]) return false;
			fi++;
			ti++;
		}
	}
	return filter[fi] == '\0' && ti == topic_len;
}

static const sub_slot_t *match_sub(const char *topic, size_t topic_len)
{
	for (int i = 0; i < s_sub_count; i++) {
		const sub_slot_t *s = &s_subs[i];
		if (s->topic[0] != '\0' && topic_filter_match(s->topic, topic, topic_len)) {
			return s;
		}
	}
	return NULL;
}

static void rx_reset(void)
{
	free(s_rx.buf);
	s_rx.buf = NULL;
	s_rx.slot = NULL;
	s_rx.total = s_rx.got = s_rx.topic_len = 0;
}

/* The first piece of a message longer than one: room for all of it. */
static void rx_begin(const sub_slot_t *s, esp_mqtt_event_handle_t evt)
{
	size_t total = (size_t)evt->total_data_len;
	size_t tlen = (size_t)evt->topic_len;

	if (total > CONFIG_ONRP_MQTT_RX_MAX || tlen > sizeof(s_rx.topic)) {
		ESP_LOGW(TAG, "%.*s: %u octets, over the cap of %u — dropped", evt->topic_len,
		         evt->topic, (unsigned)total, (unsigned)CONFIG_ONRP_MQTT_RX_MAX);
		return;
	}
	s_rx.buf = malloc(total);
	if (!s_rx.buf) {
		ESP_LOGW(TAG, "%.*s: no heap for %u octets — dropped", evt->topic_len,
		         evt->topic, (unsigned)total);
		return;
	}
	s_rx.slot = s;
	memcpy(s_rx.topic, evt->topic, tlen);
	s_rx.topic_len = tlen;
	s_rx.total = total;
	ESP_LOGI(TAG, "%.*s: %u octets in pieces", evt->topic_len, evt->topic,
	         (unsigned)total);
}

void mqtt_sub_on_data(esp_mqtt_event_handle_t evt)
{
	size_t off = (size_t)evt->current_data_offset;
	size_t len = (size_t)evt->data_len;

	if (off == 0) {
		if (s_rx.slot) {
			ESP_LOGW(TAG, "%.*s: incomplete (%u of %u octets) — dropped",
			         (int)s_rx.topic_len, s_rx.topic, (unsigned)s_rx.got,
			         (unsigned)s_rx.total);
		}
		rx_reset();
		const sub_slot_t *s = match_sub(evt->topic, (size_t)evt->topic_len);
		if (!s) {
			ESP_LOGD(TAG, "unmatched PUBLISH on '%.*s' (%d bytes)", evt->topic_len,
			         evt->topic, evt->total_data_len);
			return;
		}
		if (s->piece) {
			s_rx.slot = s;
			s_rx.total = (size_t)evt->total_data_len;
			s_rx.topic_len = MIN((size_t)evt->topic_len, sizeof(s_rx.topic));
			memcpy(s_rx.topic, evt->topic, s_rx.topic_len);
		} else if (len == (size_t)evt->total_data_len) {
			s->handler(evt->topic, (size_t)evt->topic_len, evt->data, len, s->user);
			return;
		} else {
			rx_begin(s, evt);
		}
	}
	if (!s_rx.slot) {
		return; /* the rest of a message not taken */
	}
	if (off != s_rx.got || len > s_rx.total - s_rx.got) {
		ESP_LOGW(TAG, "%.*s: piece at %u out of order — dropped", (int)s_rx.topic_len,
		         s_rx.topic, (unsigned)off);
		rx_reset();
		return;
	}
	if (s_rx.slot->piece) {
		s_rx.slot->piece(off, s_rx.total, (const uint8_t *)evt->data, len, s_rx.slot->user);
		s_rx.got += len;
		if (s_rx.got == s_rx.total) rx_reset();
		return;
	}
	memcpy(s_rx.buf + s_rx.got, evt->data, len);
	s_rx.got += len;
	if (s_rx.got == s_rx.total) {
		s_rx.slot->handler(s_rx.topic, s_rx.topic_len, s_rx.buf, s_rx.total,
		                   s_rx.slot->user);
		rx_reset();
	}
}

static esp_err_t subscribe(const char *suffix, int qos, mqtt_data_handler_t handler,
			   mqtt_piece_handler_t piece, void *user)
{
	if (s_sub_count >= MAX_SUBS) {
		ESP_LOGE(TAG, "subscription table full (%d) — bump MAX_SUBS", MAX_SUBS);
		return ESP_ERR_NO_MEM;
	}
	sub_slot_t *s = &s_subs[s_sub_count];
	*s = (sub_slot_t){
		.suffix  = suffix,
		.qos     = qos,
		.handler = handler,
		.piece   = piece,
		.user    = user,
	};
	bool expanded = expand_sub(s);
	/* Publish the slot only once it is fully written: the esp-mqtt task
	 * scans s_subs on every PUBLISH. */
	s_sub_count++;
	ESP_LOGI(TAG, "registered downlink topic tb/<gw>/%s (qos=%d)", suffix, qos);

	/* Already connected: subscribe now, not only at the next connect. */
	esp_mqtt_client_handle_t c = mqtt_priv_client();
	if (expanded && mqtt_is_connected() && c) {
		if (esp_mqtt_client_subscribe(c, s->topic, qos) < 0) {
			ESP_LOGW(TAG, "immediate subscribe(%s) failed; will retry on next reconnect",
			         s->topic);
		}
	}
	return ESP_OK;
}

esp_err_t mqtt_subscribe_tb(const char *suffix, int qos, mqtt_data_handler_t handler, void *user)
{
	if (!suffix || !handler) return ESP_ERR_INVALID_ARG;
	return subscribe(suffix, qos, handler, NULL, user);
}

esp_err_t mqtt_subscribe_tb_pieces(const char *suffix, int qos, mqtt_piece_handler_t handler,
                                   void *user)
{
	if (!suffix || !handler) return ESP_ERR_INVALID_ARG;
	return subscribe(suffix, qos, NULL, handler, user);
}
