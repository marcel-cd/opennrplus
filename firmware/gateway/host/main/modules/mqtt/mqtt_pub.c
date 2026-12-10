// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mqtt_pub.c
 * @brief  Publishing to `tb/<gateway>/<suffix>`, with the content type
 *         the cloud's ingress routes on and the cert-fingerprint user
 *         property.
 *
 * A caller never waits on the network (plan 4.5g, the bench 2026-12-06):
 * esp_mqtt_client_enqueue() takes the client's lock, which the mqtt task
 * holds through its network writes — up to the network timeout on a slow
 * connection. On slip_rx that left the radio's heartbeats unread, the host
 * reset the radio, its fresh reports came again: a reset every 7 s. So a
 * publish is copied into a bounded queue (PUB_QUEUE messages, PUB_BYTES
 * octets; full: refused and counted, as before when offline) and the
 * module's own task hands it to esp-mqtt — which also keeps the one-shot
 * publish properties with their message (one task sets and enqueues).
 */
#include "mqtt.h"
#include "mqtt_priv.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "mqtt";

/* Messages waiting: at a connect every module publishes at once (status,
 * settings, airtime, join, the boot event, the nodes' frames) — more than
 * 16 there dropped the boot event at every start. PUB_BYTES bounds the
 * heap; a slot is a pointer. */
#define PUB_QUEUE  32U
#define PUB_BYTES  (12U * 1024U) /* the heap the queued payloads may take (no PSRAM) */
#define PUB_STACK  4096U
#define PUB_PRIO   4
#define SUFFIX_MAX 96U

typedef struct {
	char suffix[SUFFIX_MAX];
	const char *content_type; /* static strings */
	bool retain;
	size_t len;
	uint8_t data[]; /* the payload */
} pub_t;

/* For the diagnostics (plan 6.2): handed to esp-mqtt, refused. */
static atomic_uint_fast32_t s_pub_ok, s_pub_err;
static atomic_size_t s_queued_bytes;
static QueueHandle_t s_q;

void mqtt_counts(uint32_t *ok, uint32_t *failed)
{
	*ok = (uint32_t)atomic_load(&s_pub_ok);
	*failed = (uint32_t)atomic_load(&s_pub_err);
}

/* The mqtt_pub task: one message at a time into esp-mqtt's outbox. */
static void send_one(const pub_t *m)
{
	esp_mqtt_client_handle_t c = mqtt_priv_client();
	char topic[160];
	int n, id = -1;

	if (mqtt_is_connected() && c != NULL) {
		n = snprintf(topic, sizeof(topic), "tb/%s/%s", mqtt_priv_client_id(), m->suffix);
		if (n > 0 && n < (int)sizeof(topic)) {
			/* esp-mqtt5's publish property is a one-shot for the next
			 * publish: set with its message (cert fingerprint, the
			 * content type the cloud routes on). */
			mqtt5_user_property_handle_t props = mqtt_priv_props();
			esp_mqtt5_publish_property_config_t pub_cfg = {
				.user_property = props,
				.content_type = m->content_type,
			};

			(void)esp_mqtt5_client_set_publish_property(c, &pub_cfg);
			/* enqueue: the mqtt task writes on its own stack; store=true
			 * keeps the QoS-1 retransmit. */
			id = esp_mqtt_client_enqueue(c, topic, (const char *)m->data, (int)m->len,
			                             /*qos=*/1, m->retain ? 1 : 0, /*store=*/true);
		}
	}
	atomic_fetch_add(id >= 0 ? &s_pub_ok : &s_pub_err, 1);
}

static void pub_task(void *arg)
{
	pub_t *m;

	(void)arg;
	for (;;) {
		if (xQueueReceive(s_q, &m, portMAX_DELAY) == pdTRUE) {
			send_one(m);
			atomic_fetch_sub(&s_queued_bytes, m->len);
			free(m);
		}
	}
}

esp_err_t mqtt_pub_init(void)
{
	s_q = xQueueCreate(PUB_QUEUE, sizeof(pub_t *));
	if (s_q == NULL || xTaskCreate(pub_task, "mqtt_pub", PUB_STACK, NULL, PUB_PRIO, NULL) !=
	                           pdPASS) {
		return ESP_ERR_NO_MEM;
	}
	return ESP_OK;
}

/* Copied and queued, never waiting: 0, or -1 (offline, too long, no
 * room: refused and counted). */
static int enqueue(const char *suffix, const void *buf, size_t len, const char *content_type,
                   bool retain)
{
	pub_t *m;

	if (!mqtt_is_connected() || s_q == NULL || strlen(suffix) >= SUFFIX_MAX ||
	    atomic_load(&s_queued_bytes) + len > PUB_BYTES ||
	    (m = malloc(sizeof(*m) + len)) == NULL) {
		atomic_fetch_add(&s_pub_err, 1);
		return -1;
	}
	strcpy(m->suffix, suffix);
	m->content_type = content_type;
	m->retain = retain;
	m->len = len;
	memcpy(m->data, buf, len);
	atomic_fetch_add(&s_queued_bytes, len);
	if (xQueueSend(s_q, &m, 0) != pdTRUE) {
		atomic_fetch_sub(&s_queued_bytes, len);
		free(m);
		atomic_fetch_add(&s_pub_err, 1);
		ESP_LOGW(TAG, "publish queue full: tb/…/%s dropped", suffix);
		return -1;
	}
	return 0;
}

static int publish_tb_with_content_type(const char *suffix, const void *buf, size_t len,
                                        const char *content_type)
{
	return enqueue(suffix, buf, len, content_type, false);
}

int mqtt_publish_tb(const char *suffix, const char *json_payload, size_t len)
{
	if (len == 0 && json_payload) {
		len = strlen(json_payload);
	}
	return publish_tb_with_content_type(suffix, json_payload, len, "application/json");
}

int mqtt_publish_tb_proto(const char *suffix, const void *buf, size_t len)
{
	return publish_tb_with_content_type(suffix, buf, len, "application/x-protobuf");
}

int mqtt_publish_tb_proto_retained(const char *suffix, const void *buf, size_t len)
{
	return enqueue(suffix, buf, len, "application/x-protobuf", true);
}

int mqtt_publish_tb_raw(const char *suffix, const void *buf, size_t len)
{
	/* Opaque payloads (end-to-end protected formats): the cloud routes
	 * them by content type, not to the JSON or protobuf decoders. */
	return publish_tb_with_content_type(suffix, buf, len, "application/octet-stream");
}
