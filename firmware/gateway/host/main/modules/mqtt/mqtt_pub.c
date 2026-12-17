// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mqtt_pub.c
 * @brief  Publishing to `tb/<gateway>/<suffix>`, with the content type
 *         the cloud's ingress routes on and the cert-fingerprint user
 *         property.
 *
 * A caller never waits on the network (the bench 2026-12-06):
 * esp_mqtt_client_enqueue() takes the client's lock, which the mqtt task
 * holds through its network writes — up to the network timeout on a slow
 * connection. On slip_rx that left the radio's heartbeats unread, the host
 * reset the radio, its fresh reports came again: a reset every 7 s. So a
 * publish is copied into a bounded queue (PUB_QUEUE messages, PUB_BYTES
 * octets; full: refused and counted, as before when offline) and the
 * module's own task hands it to esp-mqtt — which also keeps the one-shot
 * publish properties with their message (one task sets and enqueues).
 *
 * A node's message is kept when it cannot go at once — no connection to
 * the broker, or that queue full (at a connect every module publishes) —
 * in a list of HOLD_BYTES in the large memory (pub_hold.c), the oldest
 * going for a newer one when it is full, and sent in order when the
 * connection is there: the node was told "delivered" by the radio and
 * does not send it again. (Before: dropped and counted; a board's
 * information message, sent right after a gateway restart, never reached
 * the cloud, bench 2026-12-14.) Not kept over a restart of the host.
 */
#include "mqtt.h"
#include "mqtt_priv.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "pub_hold.h"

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
/* The nodes' messages kept for the cloud: 256 KiB of the PSRAM, about 300
 * reports or 150 messages of the longest kind; a record at most
 * HOLD_REC. Sent again every HOLD_MS once the connection is there. */
#define HOLD_BYTES (256U * 1024U)
#define HOLD_REC   2048U
#define HOLD_MS    50U

typedef struct {
	char suffix[SUFFIX_MAX];
	const char *content_type; /* static strings */
	bool retain;
	size_t len;
	uint8_t data[]; /* the payload */
} pub_t;

/* For the diagnostics: handed to esp-mqtt, refused. */
static atomic_uint_fast32_t s_pub_ok, s_pub_err;
static atomic_size_t s_queued_bytes;
static QueueHandle_t s_q;
/* The kept messages; s_in and s_out: a record on its way in (under the
 * lock) and out (the mqtt_pub task's). */
static struct pub_hold s_hold;
static SemaphoreHandle_t s_hold_lock;
static uint8_t *s_in, *s_out;
static atomic_uint_fast32_t s_held; /* records in the list now */
static atomic_bool s_busy;           /* the pub task holds one between queue and outbox */

void mqtt_counts(uint32_t *ok, uint32_t *failed)
{
	*ok = (uint32_t)atomic_load(&s_pub_ok);
	*failed = (uint32_t)atomic_load(&s_pub_err);
}

void mqtt_hold_counts(uint32_t *held, uint32_t *dropped)
{
	*held = (uint32_t)atomic_load(&s_held);
	*dropped = s_hold.dropped;
}

/* A message into the list of kept ones; false: no list, or too long. */
static bool hold(const char *suffix, const void *buf, size_t len, const char *content_type,
                 bool retain)
{
	pub_t *m = (pub_t *)s_in;
	bool ok;

	if (s_hold_lock == NULL || sizeof(*m) + len > HOLD_REC) {
		return false;
	}
	xSemaphoreTake(s_hold_lock, portMAX_DELAY);
	strcpy(m->suffix, suffix);
	m->content_type = content_type;
	m->retain = retain;
	m->len = len;
	memcpy(m->data, buf, len);
	ok = pub_hold_put(&s_hold, m, sizeof(*m) + len);
	if (ok && s_hold.count == 1) {
		ESP_LOGW(TAG, "no way to the broker now: the nodes' messages are kept");
	}
	atomic_store(&s_held, s_hold.count);
	xSemaphoreGive(s_hold_lock);
	return ok;
}

/* The mqtt_pub task: one message at a time into esp-mqtt's outbox; false:
 * not handed over. */
static bool send_one(const pub_t *m)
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
	return id >= 0;
}

/* The oldest kept message to the broker, when there is a connection. */
static void flush_one(void)
{
	size_t n;

	if (s_hold_lock == NULL || atomic_load(&s_held) == 0 || !mqtt_is_connected()) {
		return;
	}
	xSemaphoreTake(s_hold_lock, portMAX_DELAY);
	n = pub_hold_take(&s_hold, s_out, HOLD_REC);
	atomic_store(&s_held, s_hold.count);
	xSemaphoreGive(s_hold_lock);
	if (n == 0) {
		return;
	}

	const pub_t *m = (const pub_t *)s_out;

	if (!send_one(m)) {
		/* The connection went in between: kept again (as the newest). */
		(void)hold(m->suffix, m->data, m->len, m->content_type, m->retain);
	} else if (atomic_load(&s_held) == 0) {
		ESP_LOGI(TAG, "the kept messages are sent (%u went for newer ones since the start)",
		         (unsigned)s_hold.dropped);
	}
}

static void pub_task(void *arg)
{
	pub_t *m;

	(void)arg;
	for (;;) {
		/* Something kept: looked at again soon; else once a second. */
		TickType_t wait = pdMS_TO_TICKS(atomic_load(&s_held) != 0 ? HOLD_MS : 1000U);

		if (xQueueReceive(s_q, &m, wait) == pdTRUE) {
			atomic_store(&s_busy, true);
			(void)send_one(m);
			atomic_store(&s_busy, false);
			atomic_fetch_sub(&s_queued_bytes, m->len);
			free(m);
		}
		flush_one();
	}
}

esp_err_t mqtt_pub_init(void)
{
	/* The list of kept messages and its two records: one block of the
	 * PSRAM. Without it nothing is kept (as before). */
	uint8_t *mem = heap_caps_malloc(HOLD_BYTES + 2U * HOLD_REC, MALLOC_CAP_SPIRAM);

	if (mem != NULL && (s_hold_lock = xSemaphoreCreateMutex()) != NULL) {
		s_in = &mem[HOLD_BYTES];
		s_out = &mem[HOLD_BYTES + HOLD_REC];
		pub_hold_init(&s_hold, mem, HOLD_BYTES);
	} else {
		ESP_LOGW(TAG, "no memory to keep the nodes' messages while offline");
	}
	s_q = xQueueCreate(PUB_QUEUE, sizeof(pub_t *));
	if (s_q == NULL || xTaskCreate(pub_task, "mqtt_pub", PUB_STACK, NULL, PUB_PRIO, NULL) !=
	                           pdPASS) {
		return ESP_ERR_NO_MEM;
	}
	return ESP_OK;
}

/* Copied and queued, never waiting: 0, or -1 (offline, too long, no
 * room: refused and counted). keep: a node's message — kept for later
 * instead of refused, and behind the ones kept before it. */
static int enqueue(const char *suffix, const void *buf, size_t len, const char *content_type,
                   bool retain, bool keep)
{
	pub_t *m = NULL;

	if (strlen(suffix) >= SUFFIX_MAX) {
		atomic_fetch_add(&s_pub_err, 1);
		return -1;
	}
	if ((keep && atomic_load(&s_held) != 0) || !mqtt_is_connected() || s_q == NULL ||
	    atomic_load(&s_queued_bytes) + len > PUB_BYTES ||
	    (m = malloc(sizeof(*m) + len)) == NULL) {
		if (keep && hold(suffix, buf, len, content_type, retain)) {
			return 0;
		}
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
		if (keep && hold(suffix, buf, len, content_type, retain)) {
			return 0;
		}
		atomic_fetch_add(&s_pub_err, 1);
		ESP_LOGW(TAG, "publish queue full: tb/…/%s dropped", suffix);
		return -1;
	}
	return 0;
}

static int publish_tb_with_content_type(const char *suffix, const void *buf, size_t len,
                                        const char *content_type)
{
	return enqueue(suffix, buf, len, content_type, false, false);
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
	return enqueue(suffix, buf, len, "application/x-protobuf", true, false);
}

int mqtt_publish_tb_proto_kept(const char *suffix, const void *buf, size_t len)
{
	return enqueue(suffix, buf, len, "application/x-protobuf", false, true);
}

int mqtt_publish_tb_raw(const char *suffix, const void *buf, size_t len)
{
	/* Opaque payloads (end-to-end protected formats): the cloud routes
	 * them by content type, not to the JSON or protobuf decoders. */
	return publish_tb_with_content_type(suffix, buf, len, "application/octet-stream");
}

bool mqtt_all_sent(void)
{
	esp_mqtt_client_handle_t c = mqtt_priv_client();

	return s_q != NULL && uxQueueMessagesWaiting(s_q) == 0 && !atomic_load(&s_busy) &&
	       (c == NULL || esp_mqtt_client_get_outbox_size(c) == 0);
}
