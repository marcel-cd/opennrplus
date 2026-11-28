// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   auto_enrol.c
 */
#include "auto_enrol.h"

#include "sdkconfig.h"

#if defined(CONFIG_ONRP_GW_DEV)

#include <stdlib.h>
#include <string.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "enrol.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "identity.h"

static const char *TAG = "auto_enrol";

typedef struct {
	char serial[16];
	char token [20];
} args_t;

static void worker(void *arg)
{
	args_t *a = arg;
	ESP_LOGW(TAG, "auto-enrolling: serial=%s "
	              "(dev path — set ONRP_DEV_AUTO_ENROL_* to empty in release)",
	         a->serial);
	int rc = gateway_enrol(a->serial, a->token);
	ESP_LOGI(TAG, "auto-enrol result: rc=%d (%s)",
	         rc, gateway_enrol_strerror(rc));
	free(a);
	vTaskDelete(NULL);
}

static void on_net_up(const TyBusEvent *e)
{
	(void)e;
	static bool s_fired = false;
	if (s_fired) return;

	if (identity_is_enrolled()) {
		ESP_LOGI(TAG, "already enrolled — auto-enrol skipped");
		s_fired = true;
		return;
	}

	/* Resolve serial+token: prefer the NVS-persisted factory values
	 * (set by the user's first dev-shell `enrol` or by the §7.1
	 * re-claim-after-wipe path), and fall back to the Kconfig
	 * ONRP_DEV_AUTO_ENROL_* values for clean-flash dev kits. */
	char serial[16] = {0};
	char token [20] = {0};
	(void)identity_get_serial     (serial, sizeof(serial));
	(void)identity_get_claim_token(token,  sizeof(token));
	if (serial[0] == '\0') {
		strlcpy(serial, CONFIG_ONRP_DEV_AUTO_ENROL_SERIAL,
		        sizeof(serial));
	}
	if (token[0] == '\0') {
		strlcpy(token, CONFIG_ONRP_DEV_AUTO_ENROL_TOKEN,
		        sizeof(token));
	}
	if (serial[0] == '\0' || token[0] == '\0') {
		return;  /* nothing to enrol with — wait for dev shell or BLE */
	}

	args_t *a = malloc(sizeof(*a));
	if (!a) {
		ESP_LOGE(TAG, "OOM");
		return;
	}
	strlcpy(a->serial, serial, sizeof(a->serial));
	strlcpy(a->token,  token,  sizeof(a->token));

	BaseType_t ok = xTaskCreate(worker, "auto_enrol",
	                            /*stack=*/16 * 1024, a,
	                            tskIDLE_PRIORITY + 3, NULL);
	if (ok != pdPASS) {
		ESP_LOGE(TAG, "xTaskCreate failed");
		free(a);
		return;
	}
	s_fired = true;
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, NET_EVENT_UP, NULL, on_net_up, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
	"auto_enrol", kTable, TB_TABLE_ROW_COUNT(kTable),
	NULL);

esp_err_t auto_enrol_init(void)
{
	/* Always subscribe — at NET_UP time we'll decide whether to enrol
	 * based on the live NVS / Kconfig values. Subscribing
	 * unconditionally is what makes §7.1 re-claim recovery work:
	 * after the cert is wiped and the device restarts, NVS still
	 * carries serial+claim_token and on_net_up picks them up. */
	tyBusSubscribe(&s_sub);
	ESP_LOGI(TAG,
	         "auto-enrol armed (NVS-first, Kconfig-fallback) — "
	         "fires on first NET_UP if not yet enrolled");
	return ESP_OK;
}

#else /* !CONFIG_ONRP_GW_DEV — release */

esp_err_t auto_enrol_init(void)
{
	return ESP_OK;
}

#endif
