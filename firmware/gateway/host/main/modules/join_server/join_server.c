// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* join_server — see join_server.h. */

#include "join_server.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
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
#include "join_store.h"
#include "modules/net_config/net_config.h"
#include "modules/setup_page/setup_page.h"
#include "modules/slip_bridge/slip_bridge.h"
#include "modules/slip_fleet/slip_fleet.h"

static const char *TAG = "join_server";

#define TASK_STACK  10240U /* P-256 in mbedTLS, the message buffers */
#define TASK_PRIO   3U
#define QUEUE_LEN   3U

static QueueHandle_t s_q;
static SemaphoreHandle_t s_lock; /* s_jrc, s_cfg */
static join_key_t s_key;
static struct onrp_jrc_cfg s_cfg;
static struct onrp_jrc s_jrc; /* its places in PSRAM (places()) */
static uint32_t s_answers;
static TaskHandle_t s_task;
static atomic_bool s_forget_cloud; /* the cloud is forgotten: clear its part first */
static atomic_bool s_forget_net;   /* so is the network it followed */
static atomic_bool s_up;

/* Anybody can make a run fail, and the log is in the flash: one such
 * entry a minute. */
static void log_failed(const uint8_t eui[8], int err)
{
	static int64_t next_us;
	int64_t now = esp_timer_get_time();

	if (now >= next_us) {
		next_us = now + 60 * 1000 * 1000;
		join_log_add(JOIN_LOG_EDHOC_FAILED, eui, err);
	}
}

static void on_jrc_event(void *user, uint64_t peer, enum onrp_jrc_event ev, int err)
{
	uint8_t eui[8];
	char e[17];

	(void)user;
	join_eui64_from_u64(peer, eui);
	join_eui64_str(eui, e);
	if (ev == ONRP_JRC_EV_EDHOC_FAIL) {
		log_failed(eui, err);
	}
	ESP_LOGW(TAG, "pledge %s: %s (%d)", e,
		 ev == ONRP_JRC_EV_EDHOC_FAIL ? "EDHOC failed"
		 : ev == ONRP_JRC_EV_BUSY ? "no place free, not answered"
					      : "not taken",
		 err);
}

/* A new join part of the NetworkConfig: the network's key,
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

/* A pledge's time to prove its key (jrc.h): 1.5 times its reply time,
 * 90 s. A pledge new to the network does not have the network's settings
 * yet, it goes by the ones it was built with: never less than those give. */
static uint32_t unproven_ms(uint32_t reply_s)
{
	uint32_t s = reply_s > CONFIG_ONRP_CFG_JOIN_REPLY_S ? reply_s
							    : CONFIG_ONRP_CFG_JOIN_REPLY_S;

	return s * 1500U;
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
		if (join_button_press()) { /* still down: not a glitch */
			ESP_LOGI(TAG, "the gateway's button");
			/* An action on the setup page waits: the page counts the
			 * presses, and opens joining if this one stays alone. */
			if (!setup_page_claims_press()) {
				join_server_open(0);
			}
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
	if (it->kind == JOIN_ITEM_LOST) {
		xSemaphoreTake(s_lock, portMAX_DELAY);
		onrp_jrc_drop(&s_jrc, join_eui64_u64(it->eui64));
		xSemaphoreGive(s_lock);
		return;
	}
	if (!it->relayed && join_update_on_uplink(it->eui64, it->data, it->len)) {
		return; /* a member's answer to its Parameter Update */
	}
	net_config_cfg(&c);
	int64_t t0 = esp_timer_get_time();

	xSemaphoreTake(s_lock, portMAX_DELAY);
	s_cfg.session_ms = (uint32_t)c.join.session_s * 1000U;
	s_cfg.unproven_ms = unproven_ms(c.join.reply_s);
	int err = onrp_jrc_rx(&s_jrc, it->relayed ? join_eui64_u64(it->via) : 0U,
			      join_eui64_u64(it->eui64), it->data, it->len,
			      (uint32_t)(t0 / 1000), out, sizeof(out), &n);
	xSemaphoreGive(s_lock);
	join_eui64_str(it->eui64, e);
	ESP_LOGI(TAG, "pledge %s: %u B in, %u B out, %u ms", e, (unsigned int)it->len,
		 (unsigned int)n, (unsigned int)((esp_timer_get_time() - t0) / 1000));
	if (err == 0 && n > 0U) {
		s_answers++;
		join_frames_answer(it, out, n); /* to it, or through its router */
	}
	vTaskDelay(pdMS_TO_TICKS(10)); /* message after message: the tasks below run too */
}

/* The places whose time is over are wiped (jrc.h), also when no message
 * comes; the ms until the next one's is, 0: none in use. */
static uint32_t sweep(void)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	uint32_t ms = onrp_jrc_sweep(&s_jrc, (uint32_t)(esp_timer_get_time() / 1000));

	xSemaphoreGive(s_lock);
	return ms;
}

void join_server_drop_sessions(void)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	onrp_jrc_wipe(&s_jrc);
	(void)onrp_jrc_init(&s_jrc, &s_cfg);
	xSemaphoreGive(s_lock);
}

/* Flags, not items: the queue may be full, and these must not get
 * lost. The task sees them whenever it comes round. */
void join_server_forget_cloud(void)
{
	atomic_store(&s_forget_cloud, true);
	join_server_post(JOIN_ITEM_WAKE);
}

void join_server_forget_network(void)
{
	atomic_store(&s_forget_net, true);
	join_server_post(JOIN_ITEM_WAKE);
}

static void task(void *arg)
{
	static item_t it;

	(void)arg;
	for (;;) {
		uint32_t next = join_window_next_s();
		uint32_t rk = join_update_wait_ms();
		uint32_t rm = join_removed_wait_ms();
		uint32_t ms = next > 0U ? next * 1000U : UINT32_MAX;

		uint32_t mv = join_store_wait_ms();
		uint32_t sw = sweep();

		ms = rk > 0U && rk < ms ? rk : ms;
		ms = mv > 0U && mv < ms ? mv : ms;
		ms = sw > 0U && sw < ms ? sw : ms;
		ms = rm > 0U && rm < ms ? rm : ms;

		TickType_t wait = ms != UINT32_MAX ? pdMS_TO_TICKS(ms) : portMAX_DELAY;
		/* What the gateway itself wants first, then the radio's messages.
		 * One that comes in right after the look into the inbox wakes the
		 * task through the queue. */
		bool got = xQueueReceive(s_q, &it, join_inbox_waiting() ? 0 : wait) == pdTRUE ||
			   join_inbox_get(&it);

		/* Before the item: a message that waited is not answered for
		 * a network the gateway has forgotten. */
		bool cloud = atomic_exchange(&s_forget_cloud, false);

		if (atomic_exchange(&s_forget_net, false)) {
			join_forget_network(); /* the cloud's part with it */
		} else if (cloud) {
			join_forget_cloud();
		}
		if (got && it.kind == JOIN_ITEM_RECORD) {
			join_import(&it); /* a member's join record from the cloud */
		} else if (got) {
			handle(&it);
		}
		if (join_registry_settle()) { /* the nodes have moved to their own partition */
			join_roster_sync(); /* as at a start: one blocked or removed meanwhile */
			join_removed_check();
			(void)slip_fleet_dump_roster();
			join_update_kick();
		}
		join_window_tick();
		join_update_tick();
		join_removed_tick();
	}
}

bool join_server_queue_wait(const item_t *it, uint32_t wait_ms)
{
	return s_q != NULL && xQueueSend(s_q, it, pdMS_TO_TICKS(wait_ms)) == pdTRUE;
}

void join_server_queue_lost(const uint8_t eui64[8])
{
	static item_t it = {.kind = JOIN_ITEM_LOST}; /* the SLIP receive task's */

	if (s_q != NULL && uxQueueSpacesAvailable(s_q) > 1U) {
		memcpy(it.eui64, eui64, 8);
		(void)xQueueSend(s_q, &it, 0);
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

bool join_server_is_up(void)
{
	return atomic_load(&s_up);
}

/* The pledges' places (jrc.h): four times as many as this host can fill,
 * so they are never all taken, about 85 KB in PSRAM. One holds what a run
 * needs between two of its messages, 90 s at most, and is wiped then (sweep());
 * never anything of the network's keys. Without PSRAM: as many as an
 * ESP32 fills, from the heap. */
#define PLACES (4U * ONRP_JRC_WAITING)

static struct onrp_jrc_waiting *places(size_t *n)
{
	struct onrp_jrc_waiting *w = heap_caps_calloc(PLACES, sizeof(*w), MALLOC_CAP_SPIRAM);

	*n = w != NULL ? PLACES : ONRP_JRC_WAITING;
	return w != NULL ? w : calloc(ONRP_JRC_WAITING, sizeof(*w));
}

esp_err_t join_server_init(void)
{
	esp_err_t err;

	if (onrp_join_crypto_init() != 0) {
		return ESP_FAIL;
	}
	join_osc_init();
	err = join_report_init();
	err = err == ESP_OK ? join_log_init() : err;
	err = err == ESP_OK ? join_store_init() : err;
	err = err == ESP_OK ? join_registry_init() : err;
	err = err == ESP_OK ? join_removed_init() : err;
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
				      .joined = join_update_on_joined,
				      .unproven_ms = unproven_ms(0),
				      .session_ms = CONFIG_ONRP_CFG_JOIN_SESSION_S * 1000U};
	s_cfg.waiting = places(&s_cfg.n_waiting);
	s_lock = xSemaphoreCreateMutex();
	s_q = xQueueCreate(QUEUE_LEN, sizeof(item_t));
	if (s_lock == NULL || s_q == NULL || onrp_jrc_init(&s_jrc, &s_cfg) != 0) {
		return ESP_ERR_NO_MEM;
	}
	err = join_inbox_init();
	err = err == ESP_OK ? join_frames_init() : err;
	if (err != ESP_OK) {
		return err;
	}
	if (xTaskCreate(task, "join", TASK_STACK, NULL, TASK_PRIO, &s_task) != pdPASS) {
		return ESP_ERR_NO_MEM;
	}
	join_events_init();
	join_cmd_init();
	join_need_start();
	atomic_store(&s_up, true);
	err = join_button_init();
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "the join button is not available: %s", esp_err_to_name(err));
	}
	ESP_LOGI(TAG, "join server up: %u node(s) registered, heap %u B free", join_registry_count(),
		 (unsigned int)esp_get_free_heap_size());
	return ESP_OK;
}
