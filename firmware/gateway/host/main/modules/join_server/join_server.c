// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* join_server — see join_server.h. */

#include "join_server.h"

#include <string.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <onrp/cvg/ep.h>
#include <onrp/join/crypto.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "join_log.h"
#include "join_priv.h"
#include "join_registry.h"
#include "join_report.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "join_server";

#define TASK_STACK  10240U /* P-256 in mbedTLS, the message buffers */
#define TASK_PRIO   3U
#define QUEUE_LEN   3U
#define P_HDR       (1U + 8U + 2U) /* 'P', EUI-64, CVG endpoint (host-link.md) */
#define E_CHILD_LOST 0x02U


typedef struct {
	uint8_t kind;
	uint8_t eui64[8];
	uint16_t len;
	uint8_t data[ONRP_COJP_MSG_MAX];
} item_t;

static QueueHandle_t s_q;
static SemaphoreHandle_t s_lock; /* s_jrc, s_cfg */
static join_key_t s_key;
static struct onrp_jrc_cfg s_cfg;
static struct onrp_jrc s_jrc;
static uint32_t s_answers;
static TaskHandle_t s_task;

static uint64_t peer_of(const uint8_t eui64[8])
{
	uint64_t p = 0;

	for (int i = 0; i < 8; i++) {
		p = (p << 8) | eui64[i];
	}
	return p;
}

static void send_p(const uint8_t eui64[8], const uint8_t *msg, size_t len)
{
	static uint8_t buf[P_HDR + ONRP_COJP_MSG_MAX];

	buf[0] = 'P';
	memcpy(&buf[1], eui64, 8);
	buf[9] = (uint8_t)(ONRP_CVG_EP_COJP & 0xFFU);
	buf[10] = (uint8_t)(ONRP_CVG_EP_COJP >> 8);
	memcpy(&buf[P_HDR], msg, len);
	esp_err_t err = slip_bridge_send(buf, P_HDR + len);

	if (err != ESP_OK) {
		ESP_LOGW(TAG, "to the radio: %s", esp_err_to_name(err));
	}
}

static void on_jrc_event(void *user, uint64_t peer, enum onrp_jrc_event ev, int err)
{
	uint8_t eui[8];

	(void)user;
	for (int i = 7; i >= 0; i--, peer >>= 8) {
		eui[i] = (uint8_t)peer;
	}
	if (ev == ONRP_JRC_EV_EDHOC_FAIL) {
		join_log_add(JOIN_LOG_EDHOC_FAILED, eui, err);
	}
	ESP_LOGW(TAG, "pledge %02x%02x%02x%02x%02x%02x%02x%02x: %s (%d)", eui[0], eui[1], eui[2],
		 eui[3], eui[4], eui[5], eui[6], eui[7],
		 ev == ONRP_JRC_EV_EDHOC_FAIL ? "EDHOC failed"
		 : ev == ONRP_JRC_EV_BUSY     ? "no free session"
					      : "not taken",
		 err);
}

/* A new join part of the NetworkConfig (plan 3.4c): the network's key,
 * if it changed; joins under way start over. */
static void rekey(void)
{
	static join_key_t k;

	if (join_key_load(&k) == ESP_OK) {
		xSemaphoreTake(s_lock, portMAX_DELAY);
		if (memcmp(k.fp, s_key.fp, sizeof(k.fp)) != 0) {
			onrp_jrc_wipe(&s_jrc);
			s_key = k;
			s_cfg.cred_len = s_key.cred_len;
			(void)onrp_jrc_init(&s_jrc, &s_cfg);
			ESP_LOGI(TAG, "the network's join key is now %s", s_key.fp);
		}
		xSemaphoreGive(s_lock);
	}
	memset(&k, 0, sizeof(k));
}

static void handle(const item_t *it)
{
	static uint8_t out[ONRP_COJP_MSG_MAX];
	struct onrp_mac_cfg c;
	size_t n = 0;
	char e[17];

	if (it->kind == JOIN_ITEM_WAKE) {
		return;
	}
	if (it->kind == JOIN_ITEM_BUTTON) {
		if (join_button_pressed()) { /* still: not a glitch */
			ESP_LOGI(TAG, "the gateway's button");
			join_server_open(0);
		}
		return;
	}
	if (it->kind == JOIN_ITEM_NETWORK) {
		rekey();
		return;
	}
	if (it->kind == JOIN_ITEM_ROSTER) {
		join_roster_sync();
		return;
	}
	if (it->kind == JOIN_ITEM_KEYS) {
		join_rekey_kick();
		return;
	}
	if (it->kind == JOIN_ITEM_LOST) {
		xSemaphoreTake(s_lock, portMAX_DELAY);
		onrp_jrc_drop(&s_jrc, peer_of(it->eui64));
		xSemaphoreGive(s_lock);
		return;
	}
	if (join_rekey_on_uplink(it->eui64, it->data, it->len)) {
		return; /* a member's answer to its Parameter Update (5.5) */
	}
	join_cfg(&c);
	int64_t t0 = esp_timer_get_time();

	xSemaphoreTake(s_lock, portMAX_DELAY);
	s_cfg.session_ms = (uint32_t)c.join.session_s * 1000U;
	int err = onrp_jrc_rx(&s_jrc, peer_of(it->eui64), it->data, it->len,
			      (uint32_t)(t0 / 1000), out, sizeof(out), &n);
	xSemaphoreGive(s_lock);
	join_eui64_str(it->eui64, e);
	ESP_LOGI(TAG, "pledge %s: %u B in, %u B out, %u ms", e, (unsigned int)it->len,
		 (unsigned int)n, (unsigned int)((esp_timer_get_time() - t0) / 1000));
	if (err == 0 && n > 0U) {
		s_answers++;
		send_p(it->eui64, out, n);
	}
}

static void task(void *arg)
{
	static item_t it;

	(void)arg;
	for (;;) {
		uint32_t next = join_window_next_s();
		uint32_t rk = join_rekey_wait_ms();
		uint32_t ms = next > 0U ? next * 1000U : UINT32_MAX;

		ms = rk > 0U && rk < ms ? rk : ms;

		TickType_t wait = ms != UINT32_MAX ? pdMS_TO_TICKS(ms) : portMAX_DELAY;

		if (xQueueReceive(s_q, &it, wait) == pdTRUE) {
			handle(&it);
		}
		join_window_tick();
		join_rekey_tick();
	}
}

/* 'E' from the radio: sub_type, EUI-64, Long RD ID (host-link.md). */
static void on_e_frame(const uint8_t *payload, size_t len, void *user)
{
	static item_t it; /* the SLIP receive task's, like the uplink's */

	(void)user;
	if (len >= 1U + 8U && payload[0] == E_CHILD_LOST) {
		it.kind = JOIN_ITEM_LOST;
		it.len = 0;
		memcpy(it.eui64, &payload[1], 8);
		(void)xQueueSend(s_q, &it, 0);
	}
}

/* Only the SLIP receive task calls it (4 KB of stack): the item is static. */
void join_server_handle_uplink(const uint8_t eui64[8], const uint8_t *payload, size_t len)
{
	static item_t it;

	if (s_q == NULL || len == 0U || len > sizeof(it.data)) {
		ESP_LOGW(TAG, "CoJP message of %u B dropped", (unsigned int)len);
		return;
	}
	it.kind = JOIN_ITEM_MSG;
	it.len = (uint16_t)len;
	memcpy(it.eui64, eui64, 8);
	memcpy(it.data, payload, len);
	if (xQueueSend(s_q, &it, 0) != pdTRUE) {
		ESP_LOGW(TAG, "busy: a CoJP message dropped (the pledge repeats)");
	}
}

void join_server_post(uint8_t kind)
{
	static item_t items[JOIN_ITEM_LAST + 1]; /* one per kind: no stack, no lock */

	if (s_q != NULL && kind <= JOIN_ITEM_LAST) {
		items[kind].kind = kind;
		(void)xQueueSend(s_q, &items[kind], 0);
	}
}

void join_server_post_from_isr(uint8_t kind)
{
	static item_t press = {.kind = JOIN_ITEM_BUTTON};
	BaseType_t woken = pdFALSE;

	if (s_q != NULL && kind == JOIN_ITEM_BUTTON) {
		(void)xQueueSendFromISR(s_q, &press, &woken);
		portYIELD_FROM_ISR(woken);
	}
}

void join_server_status(join_server_status_t *out)
{
	memset(out, 0, sizeof(*out));
	out->window_left_s = join_window_left_how(JOIN_HOW_LOCAL);
	out->remote_left_s = join_window_left_how(JOIN_HOW_REMOTE);
	out->nodes = join_registry_count();
	if (s_lock != NULL) {
		xSemaphoreTake(s_lock, portMAX_DELAY);
		memcpy(out->key_fp, s_key.fp, sizeof(out->key_fp));
		out->sessions = onrp_jrc_active(&s_jrc, (uint32_t)(esp_timer_get_time() / 1000));
		xSemaphoreGive(s_lock);
	}
	out->answers = s_answers;
	out->stack_left = s_task != NULL ? (uint32_t)uxTaskGetStackHighWaterMark(s_task) : 0U;
	out->heap_free = esp_get_free_heap_size();
	out->heap_lowest = esp_get_minimum_free_heap_size();
}

esp_err_t join_server_init(void)
{
	esp_err_t err;

	if (onrp_join_crypto_init() != 0 || join_cfg_init() != ESP_OK) {
		return ESP_FAIL;
	}
	err = join_report_init();
	err = err == ESP_OK ? join_log_init() : err;
	err = err == ESP_OK ? join_registry_init() : err;
	err = err == ESP_OK ? join_osc_init() : err;
	if (err == ESP_OK) {
		join_roster_init();
	}
	err = err == ESP_OK ? join_key_load(&s_key) : err;
	if (err != ESP_OK) {
		return err;
	}
	s_cfg = (struct onrp_jrc_cfg){.sk = s_key.sk, .cred = s_key.cred,
				      .cred_len = s_key.cred_len, .kid = &s_key.kid,
				      .kid_len = 1, .admit = join_admit, .event = on_jrc_event,
				      .joined = join_rekey_on_joined,
				      .session_ms = 180000U};
	s_lock = xSemaphoreCreateMutex();
	s_q = xQueueCreate(QUEUE_LEN, sizeof(item_t));
	if (s_lock == NULL || s_q == NULL || onrp_jrc_init(&s_jrc, &s_cfg) != 0) {
		return ESP_ERR_NO_MEM;
	}
	err = slip_bridge_register_app_handler('E', on_e_frame, NULL);
	if (err != ESP_OK) {
		return err;
	}
	if (xTaskCreate(task, "join", TASK_STACK, NULL, TASK_PRIO, &s_task) != pdPASS) {
		return ESP_ERR_NO_MEM;
	}
	join_events_init();
	join_cmd_init();
	err = join_button_init();
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "the join button is not available: %s", esp_err_to_name(err));
	}
	ESP_LOGI(TAG, "join server up: %u node(s) registered, heap %u B free", join_registry_count(),
		 (unsigned int)esp_get_free_heap_size());
	return ESP_OK;
}
