// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   time_sync.c
 */
#include "time_sync.h"

#include <stdint.h>
#include <sys/time.h>
#include <time.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

static const char *TAG = "time_sync";

#define BIT_SYNCED  (1u << 0)

static EventGroupHandle_t s_evt;
static bool               s_started;
static bool               s_first_sync_published;

static void on_sync_cb(struct timeval *tv)
{
	(void)tv;
	struct tm now;
	time_t t = (tv && tv->tv_sec) ? tv->tv_sec : time(NULL);
	gmtime_r(&t, &now);
	ESP_LOGI(TAG, "SNTP sync: %04d-%02d-%02dT%02d:%02d:%02dZ",
	         now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
	         now.tm_hour, now.tm_min, now.tm_sec);

	if (s_evt) xEventGroupSetBits(s_evt, BIT_SYNCED);

	if (!s_first_sync_published) {
		s_first_sync_published = true;
		tyBusPublish(TIME_EVENT_SYNCED, NULL, 0);
	}
}

static void start_sntp_once(void)
{
	if (s_started) return;
	s_started = true;

	esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
	cfg.sync_cb = on_sync_cb;
	esp_err_t err = esp_netif_sntp_init(&cfg);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "esp_netif_sntp_init -> %s", esp_err_to_name(err));
		s_started = false;
		return;
	}
	ESP_LOGI(TAG, "SNTP started (server pool.ntp.org)");
}

static void act_on_net_up(const TyBusEvent *e)
{
	(void)e;
	start_sntp_once();
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, NET_EVENT_UP, NULL, act_on_net_up, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
	"time_sync", kTable, TB_TABLE_ROW_COUNT(kTable),
	NULL);

esp_err_t time_sync_init(void)
{
	s_evt = xEventGroupCreate();
	if (!s_evt) return ESP_ERR_NO_MEM;
	tyBusSubscribe(&s_sub);
	ESP_LOGI(TAG, "registered; awaiting NET_UP");
	return ESP_OK;
}

bool time_sync_is_synced(void)
{
	if (!s_evt) return false;
	return (xEventGroupGetBits(s_evt) & BIT_SYNCED) != 0;
}

esp_err_t time_sync_wait(uint32_t timeout_ms)
{
	if (!s_evt) return ESP_ERR_INVALID_STATE;
	EventBits_t got = xEventGroupWaitBits(
		s_evt, BIT_SYNCED, pdFALSE, pdTRUE,
		pdMS_TO_TICKS(timeout_ms));
	return (got & BIT_SYNCED) ? ESP_OK : ESP_ERR_TIMEOUT;
}
