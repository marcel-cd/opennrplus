// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hello.c
 * @brief  The hello task (hello.h): without a certificate a hello, and
 *         again after its answer, until the gateway is added; with one,
 *         a check when it is asked for — then the task ends. Where a
 *         hello goes: hello_where.c; the hello itself: hello_ask.c; the
 *         check: hello_check.c.
 */
#include "hello.h"
#include "hello_priv.h"

#include <string.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "discover.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "identity.h"
#include "keystore/keystore.h"
#include "modules/join_server/join_registry.h"
#include "modules/net/net.h"
#include "modules/net_config/net_config.h"
#include "sdkconfig.h"

static const char *TAG = "cloud.hello";

/* A stack that fits a TLS handshake. */
#define TASK_STACK (16 * 1024)
#define TASK_PRIO  (tskIDLE_PRIORITY + 3)

/* The pause before the next hello, after the answer … */
#define PENDING_MS     5000  /* seen: an operator has not added the gateway yet */
#define REFUSED_MS     30000 /* also: added by a cloud that is not its own, or
                              * that a person has to accept first */
#define UNREACHABLE_MS 10000 /* none, or one that is no answer */
/* … and before the LAN is asked again when no cloud answered. */
#define LOOK_AGAIN_MS  5000

static SemaphoreHandle_t s_lock; /* s_task, s_check */
static TaskHandle_t s_task;
static bool s_check; /* a check is asked for (hello_check()) */

/* Until the time is over, a person gave a pairing code or the network
 * came up (hello_kick). */
static void pause_ms(uint32_t ms)
{
	(void)ulTaskNotifyTake(pdTRUE, ms == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(ms));
}

/* A hello of a gateway without a certificate: its state from the
 * answer, and the pause before the next. */
static void one_hello(hello_ask_t *ask)
{
	hello_round_t r;

	if (!net_is_up()) {
		hello_state_set(HELLO_NO_NET, "");
		pause_ms(UINT32_MAX);
		return;
	}
	hello_round(ask, true, &r);
	switch (r.answer) {
	case HELLO_ANSWER_ADDED:
	case HELLO_ANSWER_SAME:
		hello_state_set(HELLO_ADDED, r.host);
		tyBusPublish(CLOUD_EVENT_ENROLLED, NULL, 0);
		break;
	case HELLO_ANSWER_PENDING:
		/* At its own cloud's address it was added before. */
		hello_state_set(r.at == HELLO_AT_OWN ? HELLO_UNLISTED : HELLO_WAITING, r.host);
		pause_ms(PENDING_MS);
		break;
	case HELLO_ANSWER_REFUSED:
		hello_state_set(HELLO_REFUSED, r.host);
		pause_ms(REFUSED_MS);
		break;
	case HELLO_ANSWER_NOT_OURS:
		hello_state_set(HELLO_NOT_OURS, r.host);
		pause_ms(REFUSED_MS);
		break;
	case HELLO_ANSWER_OFFER:
		/* A person's word ends the pause (hello_accept()). */
		hello_state_set(HELLO_OFFER, r.host);
		pause_ms(REFUSED_MS);
		break;
	case HELLO_ANSWER_REPLACED:
		hello_replaced(r.host);
		pause_ms(PENDING_MS); /* then the hello with its own network */
		break;
	default:
		if (r.at == HELLO_AT_NONE) {
			hello_state_set(HELLO_LOOKING, "");
			pause_ms(LOOK_AGAIN_MS);
		} else {
			hello_state_set(HELLO_UNREACHABLE, r.host);
			pause_ms(UNREACHABLE_MS);
		}
		break;
	}
}

static void task(void *arg)
{
	hello_ask_t *ask;

	(void)arg;
	while ((ask = hello_ask_new()) == NULL) {
		ESP_LOGE(TAG, "no memory for the hello");
		vTaskDelay(pdMS_TO_TICKS(UNREACHABLE_MS));
	}
	for (;;) {
		while (!identity_is_enrolled()) {
			one_hello(ask);
		}
		/* Leave as an added gateway with no check to do only, and say so
		 * under the lock: a wipe or a check asked for in between finds
		 * this task, a later one starts a new one. */
		xSemaphoreTake(s_lock, portMAX_DELAY);
		bool added = identity_is_enrolled();
		bool check = added && s_check;

		s_check = false;
		if (added && !check) {
			s_task = NULL;
		}
		xSemaphoreGive(s_lock);
		if (check) {
			hello_check_run(ask);
		} else if (added) {
			break;
		}
	}
	hello_ask_free(ask);
	vTaskDelete(NULL);
}

/* The task has something to do: end its pause, or start it. Under the
 * lock the task does not end: its handle is good to notify. */
static esp_err_t wake(bool check)
{
	esp_err_t err = ESP_OK;

	xSemaphoreTake(s_lock, portMAX_DELAY);
	bool added = identity_is_enrolled();

	s_check = s_check || (check && added);
	if (s_task != NULL) {
		xTaskNotifyGive(s_task);
	} else if ((!added || s_check) &&
	           xTaskCreate(task, "hello", TASK_STACK, NULL, TASK_PRIO, &s_task) != pdPASS) {
		s_task = NULL;
		s_check = false;
		err = ESP_ERR_NO_MEM;
		ESP_LOGE(TAG, "the hello task did not start");
	}
	xSemaphoreGive(s_lock);
	return err;
}

void hello_kick(void)
{
	(void)wake(false);
}

esp_err_t hello_check(void)
{
	return identity_is_enrolled() ? wake(true) : ESP_ERR_INVALID_STATE;
}

/* What the cloud gave is wiped; every module drops what it holds of
 * that cloud's network (CLOUD_EVENT_FORGOTTEN). */
static void forget(bool keep_pin)
{
	identity_forget_cloud(keep_pin);
	tyBusPublish(CLOUD_EVENT_FORGOTTEN, NULL, 0);
}

/* The join server lets go of a followed network's nodes on its own task
 * (NETCFG_EVENT_LEFT): the next hello must not count them, or the cloud
 * would take the gateway for one that runs a network. 2 s at most. */
static void wait_nodes_gone(void)
{
	for (int i = 0; i < 40 && join_registry_count() > 0; i++) {
		vTaskDelay(pdMS_TO_TICKS(50));
	}
}

void hello_forget(void)
{
	bool follower = net_config_role() != NET_CONFIG_OWNER;

	forget(false);
	hello_offer_clear(); /* from before: the next cloud needs a new word */
	hello_pair_clear();
	if (follower) {
		wait_nodes_gone();
	}
	ESP_LOGW(TAG, "let go from its cloud: the certificate, the code and the pin are wiped; "
	              "saying hello again");
	hello_state_set(net_is_up() ? HELLO_LOOKING : HELLO_NO_NET, "");
	hello_kick();
}

void hello_unlisted(const char *host)
{
	forget(true);
	ESP_LOGW(TAG, "the cloud at %s no longer lists this gateway: its certificate and its "
	              "code are wiped, it still belongs to that cloud", host);
	hello_state_set(HELLO_UNLISTED, host);
}

void hello_replaced(const char *host)
{
	if (identity_is_enrolled()) {
		forget(true); /* its certificate is revoked: the new board has its own */
	}
	ESP_LOGW(TAG, "the cloud at %s has a new board in this gateway's place, with its network "
	              "(its CA's proof verified): the network goes, the gateway makes its own "
	              "and waits to be added again", host);
	(void)net_config_leave("a new board took its place");
	wait_nodes_gone();
	hello_state_set(HELLO_UNLISTED, host);
}

static void on_net_up(const TyBusEvent *e)
{
	(void)e;
	hello_kick();
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, NET_EVENT_UP, NULL, on_net_up, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("hello", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t hello_init(void)
{
	char text[HELLO_TEXT_MAX];
	char url[CLOUD_URL_MAX];

	s_lock = xSemaphoreCreateMutex();
	if (s_lock == NULL) {
		return ESP_ERR_NO_MEM;
	}
	/* Without its key no hello: logged there, the task tries again. */
	if (keystore_init() == ESP_OK) {
		ESP_LOGI(TAG, "this gateway's fingerprint: %s", keystore_fingerprint());
	}
	/* Without mDNS no cloud is found in the LAN: an address given with
	 * a pairing code and the one built in still work. */
	(void)discover_init();
	if (strlen(CONFIG_ONRP_CLOUD_URL) > 0 &&
	    cloud_url_normalise(CONFIG_ONRP_CLOUD_URL, url, sizeof(url)) != ESP_OK) {
		ESP_LOGE(TAG, "CONFIG_ONRP_CLOUD_URL is not a cloud's address: looking in the LAN");
	}
	if (!identity_is_enrolled() && identity_has_pin()) {
		url[0] = '\0';
		(void)identity_get_cloud_url(url, sizeof(url));
		ESP_LOGI(TAG, "this gateway belongs to the cloud at %s, which does not list it",
		         url[0] != '\0' ? url : "an address it did not keep");
	}
	tyBusSubscribe(&s_sub);
	hello_state_text(text, sizeof(text));
	ESP_LOGI(TAG, "%s", text);
	hello_kick();
	return ESP_OK;
}
