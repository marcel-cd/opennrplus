// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   standing.c
 * @brief  See standing.h: the broker's outcomes counted (the rule:
 *         standing_rule.c), the timer of the first and the daily check.
 *         Everything here runs on the bus task.
 */
#include "standing.h"
#include "standing_rule.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "hello.h"
#include "identity.h"
#include "modules/net/net.h"

static const char *TAG = "cloud.standing";

/* The first check after the start, and from one to the next. */
#define FIRST_US (60LL * 1000000LL)
#define DAILY_US (24LL * 3600LL * 1000000LL)
/* Up to this much later each day: gateways that started together — a
 * power cut — do not all ask their cloud in the same second for ever. */
#define SPREAD_S 600U

/* The timer's callback only says so: the check is asked for from the
 * bus task. */
TB_EVENT_NAME(STANDING, DUE);

static standing_rule_t s_rule;
static esp_timer_handle_t s_timer;

/* An attempt to reach the broker failed, or a session with it ended. */
static void on_broker_failed(const TyBusEvent *e)
{
	(void)e;
	/* Without the network it is not the broker that fails; without a
	 * certificate the gateway is not at the broker at all. */
	if (!net_is_up() || !identity_is_enrolled()) {
		return;
	}
	if (standing_rule_failed(&s_rule, esp_timer_get_time())) {
		ESP_LOGW(TAG, "the broker failed %u times in a row: asking the cloud where "
		              "this gateway stands", s_rule.failures);
		(void)hello_check();
	}
}

static void on_ok(const TyBusEvent *e)
{
	(void)e;
	standing_rule_ok(&s_rule);
}

static void on_due(const TyBusEvent *e)
{
	int64_t next = DAILY_US + (int64_t)(esp_random() % SPREAD_S) * 1000000LL;

	(void)e;
	if (identity_is_enrolled()) {
		if (net_is_up()) {
			ESP_LOGI(TAG, "asking the cloud where this gateway stands");
			(void)hello_check();
		} else {
			next = FIRST_US; /* nobody to ask yet: in a minute */
		}
	}
	(void)esp_timer_start_once(s_timer, (uint64_t)next);
}

static void timer_cb(void *arg)
{
	(void)arg;
	tyBusPublish(STANDING_EVENT_DUE, NULL, 0);
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, BROKER_EVENT_CONNECT_FAILED, NULL, on_broker_failed, NULL, NULL, false },
	{ NULL, BROKER_EVENT_DISCONNECTED,   NULL, on_broker_failed, NULL, NULL, false },
	{ NULL, BROKER_EVENT_CONNECTED,      NULL, on_ok,            NULL, NULL, false },
	{ NULL, NET_EVENT_DOWN,              NULL, on_ok,            NULL, NULL, false },
	{ NULL, STANDING_EVENT_DUE,          NULL, on_due,           NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("standing", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t standing_init(void)
{
	const esp_timer_create_args_t args = {.callback = &timer_cb, .name = "standing"};
	esp_err_t err = esp_timer_create(&args, &s_timer);

	if (err == ESP_OK) {
		tyBusSubscribe(&s_sub);
		err = esp_timer_start_once(s_timer, (uint64_t)FIRST_US);
	}
	return err;
}
