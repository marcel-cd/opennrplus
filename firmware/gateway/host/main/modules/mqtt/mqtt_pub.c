// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mqtt_pub.c
 * @brief  Publishing to `tb/<gateway>/<suffix>`, with the content type
 *         the cloud's ingress routes on and the cert-fingerprint user
 *         property.
 */
#include "mqtt.h"
#include "mqtt_priv.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"

static const char *TAG = "mqtt";

/* `content_type` is the MQTT v5 PUBLISH property; NULL omits it. */
/* For the diagnostics (plan 6.2): enqueued, refused. */
static atomic_uint_fast32_t s_pub_ok, s_pub_err;

void mqtt_counts(uint32_t *ok, uint32_t *failed)
{
	*ok = (uint32_t)atomic_load(&s_pub_ok);
	*failed = (uint32_t)atomic_load(&s_pub_err);
}

static int enqueue(const char *suffix, const void *buf, size_t len, const char *content_type,
                   bool retain);

static int publish_tb_with_content_type(const char *suffix, const void *buf, size_t len,
                                        const char *content_type)
{
	int id = enqueue(suffix, buf, len, content_type, false);

	atomic_fetch_add(id >= 0 ? &s_pub_ok : &s_pub_err, 1);
	return id;
}

static int enqueue(const char *suffix, const void *buf, size_t len, const char *content_type,
                   bool retain)
{
	esp_mqtt_client_handle_t c = mqtt_priv_client();

	if (!mqtt_is_connected() || !c) {
		return -1;
	}
	char topic[160];
	int n = snprintf(topic, sizeof(topic), "tb/%s/%s", mqtt_priv_client_id(), suffix);
	if (n < 0 || n >= (int)sizeof(topic)) {
		ESP_LOGE(TAG, "topic overflow for suffix=%s", suffix);
		return -1;
	}

	/* esp-mqtt5 publish_property is a one-shot — it applies to the next
	 * publish only. Always (re)assert it so cert-fingerprint and
	 * content-type both land on the wire. */
	mqtt5_user_property_handle_t props = mqtt_priv_props();
	if (props || content_type) {
		esp_mqtt5_publish_property_config_t pub_cfg = {
			.user_property = props,
			.content_type  = content_type,
		};
		(void)esp_mqtt5_client_set_publish_property(c, &pub_cfg);
	}

	/* enqueue, NOT publish: esp_mqtt_client_publish() runs the TLS write
	 * in the caller's task; on the uplink path that is slip_rx (4 KB
	 * stack, nanopb on it already), which it overflows. enqueue() stores
	 * into the outbox and the mqtt task writes on its own stack.
	 * store=true keeps the QoS-1 retransmit; >= 0 accepted, -2 outbox
	 * full. */
	return esp_mqtt_client_enqueue(c, topic, buf, (int)len, /*qos=*/1, retain ? 1 : 0,
	                               /*store=*/true);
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
	int id = enqueue(suffix, buf, len, "application/x-protobuf", true);

	atomic_fetch_add(id >= 0 ? &s_pub_ok : &s_pub_err, 1);
	return id;
}

int mqtt_publish_tb_raw(const char *suffix, const void *buf, size_t len)
{
	/* Opaque payloads (end-to-end protected formats): the cloud routes
	 * them by content type, not to the JSON or protobuf decoders. */
	return publish_tb_with_content_type(suffix, buf, len, "application/octet-stream");
}
