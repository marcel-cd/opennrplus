// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   reenrol_guard.c
 */
#include "reenrol_guard.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "config/config.h"
#include "config/config_keys.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "identity.h"

static const char *TAG = "reenrol_guard";

/* Contract §7.1: 5 consecutive disconnects across ≥ 5 minutes. */
#define THRESHOLD_FAILS    5
#define THRESHOLD_US       (5LL * 60LL * 1000000LL)

static int     s_streak             = 0;
static int64_t s_streak_started_us  = 0;
static bool    s_net_up             = false;

static void reset_streak(const char *why)
{
	if (s_streak > 0) {
		ESP_LOGI(TAG, "streak reset (%s)", why);
	}
	s_streak = 0;
	s_streak_started_us = 0;
}

static void wipe_cert_bundle(void)
{
	(void)config_erase(CFG_CLOUD_CERT_PEM);
	(void)config_erase(CFG_CLOUD_CHAIN_PEM);
	(void)config_erase(CFG_CLOUD_PRIV_KEY_PEM);
	(void)config_erase(CFG_CLOUD_BROKER_HOST);
	(void)config_erase(CFG_CLOUD_BROKER_PORT);
	(void)config_erase(CFG_CLOUD_CERT_FINGERPRINT);
	(void)config_erase(CFG_CLOUD_CERT_VALID_UNTIL);
	/* Deliberately keep CFG_FACTORY_SERIAL + CFG_FACTORY_CLAIM_TOKEN —
	 * the next first-boot re-uses them to enrol under the new tenant. */
}

/* ---- subscribers ---- */

static void on_net_up(const TyBusEvent *e)
{
	(void)e;
	s_net_up = true;
}

static void on_net_down(const TyBusEvent *e)
{
	(void)e;
	s_net_up = false;
	reset_streak("NET_DOWN");
}

static void on_broker_connected(const TyBusEvent *e)
{
	(void)e;
	reset_streak("BROKER_CONNECTED");
}

static void on_broker_disconnected(const TyBusEvent *e)
{
	(void)e;
	if (!identity_is_enrolled() || !s_net_up) {
		return;
	}

	int64_t now = esp_timer_get_time();
	if (s_streak == 0) {
		s_streak_started_us = now;
	}
	s_streak++;
	int64_t elapsed = now - s_streak_started_us;
	ESP_LOGW(TAG,
	         "broker disconnect #%d in current streak "
	         "(%lld s elapsed, need ≥%lld s + ≥%d fails to wipe)",
	         s_streak,
	         (long long)(elapsed / 1000000),
	         (long long)(THRESHOLD_US / 1000000),
	         THRESHOLD_FAILS);

	if (s_streak >= THRESHOLD_FAILS && elapsed >= THRESHOLD_US) {
		ESP_LOGE(TAG,
		         "§7.1 threshold reached — broker has been rejecting "
		         "us for %lld s across %d disconnects. Wiping cert "
		         "bundle and rebooting to re-enrol. Claim token + "
		         "factory serial are kept (sticker is permanent).",
		         (long long)(elapsed / 1000000), s_streak);
		wipe_cert_bundle();
		/* Brief pause so the log line lands on the wire / serial. */
		vTaskDelay(pdMS_TO_TICKS(500));
		esp_restart();
	}
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, NET_EVENT_UP,             NULL, on_net_up,
	  NULL, NULL, false },
	{ NULL, NET_EVENT_DOWN,           NULL, on_net_down,
	  NULL, NULL, false },
	{ NULL, BROKER_EVENT_CONNECTED,   NULL, on_broker_connected,
	  NULL, NULL, false },
	{ NULL, BROKER_EVENT_DISCONNECTED,NULL, on_broker_disconnected,
	  NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
	"reenrol_guard", kTable, TB_TABLE_ROW_COUNT(kTable),
	NULL);

esp_err_t reenrol_guard_init(void)
{
	tyBusSubscribe(&s_sub);
	ESP_LOGI(TAG,
	         "armed (will wipe cert + reboot after %d disconnects "
	         "spanning ≥%lld s — contract §7.1)",
	         THRESHOLD_FAILS,
	         (long long)(THRESHOLD_US / 1000000));
	return ESP_OK;
}
