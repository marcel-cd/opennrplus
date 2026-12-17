// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   enrol_http.c
 * @brief  One POST of a protobuf body to a cloud, its answer collected.
 *
 * The gateway's only HTTP(S) request: everything after it is MQTT. The
 * messages are protobuf (cloud-enrol_001.proto) on the nanopb runtime
 * the MQTT path needs anyway — no JSON parser in the link map.
 */
#include "enrol.h"

#include <string.h>

#include "cloud_url.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"

#define HTTP_TIMEOUT_MS 15000

typedef struct {
	uint8_t *buf;
	size_t   off;
	size_t   cap;
	bool     overflow;
} rx_state_t;

static esp_err_t on_http_event(esp_http_client_event_t *evt)
{
	rx_state_t *s = (rx_state_t *)evt->user_data;

	if (evt->event_id != HTTP_EVENT_ON_DATA || s == NULL) {
		return ESP_OK;
	}
	if (s->off + (size_t)evt->data_len > s->cap) {
		s->overflow = true; /* the rest is dropped; the caller is told */
		return ESP_OK;
	}
	memcpy(s->buf + s->off, evt->data, (size_t)evt->data_len);
	s->off += (size_t)evt->data_len;
	return ESP_OK;
}

esp_err_t enrol_http_post(const char *url, const uint8_t *body, size_t body_len,
                          uint8_t *rx, size_t rx_cap, size_t *rx_len, int *status)
{
	rx_state_t state = { .buf = rx, .cap = rx_cap };
	esp_http_client_config_t cfg = {
		.url           = url,
		.method        = HTTP_METHOD_POST,
		.timeout_ms    = HTTP_TIMEOUT_MS,
		.event_handler = on_http_event,
		.user_data     = &state,
	};

	*rx_len = 0;
	*status = 0;
	if (cloud_url_is_https(url)) {
		cfg.crt_bundle_attach = esp_crt_bundle_attach;
	}

	esp_http_client_handle_t c = esp_http_client_init(&cfg);

	if (c == NULL) {
		return ESP_ERR_NO_MEM;
	}

	esp_err_t err = esp_http_client_set_header(c, "Content-Type", "application/x-protobuf");

	if (err == ESP_OK) {
		err = esp_http_client_set_post_field(c, (const char *)body, (int)body_len);
	}
	if (err == ESP_OK) {
		err = esp_http_client_perform(c);
	}
	if (err == ESP_OK) {
		*status = esp_http_client_get_status_code(c);
	}
	esp_http_client_cleanup(c);
	if (err == ESP_OK && state.overflow) {
		err = ESP_ERR_INVALID_SIZE;
	}
	if (err == ESP_OK) {
		*rx_len = state.off;
	}
	return err;
}
