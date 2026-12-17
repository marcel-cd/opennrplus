// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   wifi.c
 * @brief  Wi-Fi STA backend for the net orchestrator.
 *
 * Reads SSID/PSK from the config registry (NVS-backed; Kconfig values
 * are first-boot defaults). Subscribes to CONFIG_EVENT_COMMITTED so a
 * BLE-driven re-provisioning takes effect without a reboot.
 *
 * Driver events are translated into net_transport_up/down() — the
 * orchestrator owns NET_UP/NET_DOWN.
 */
#include "net_internal.h"

#include <string.h>
#include "bus/events.h"
#include "bus/tybus.h"
#include "config/config.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "sdkconfig.h"

static const char *TAG = "net.wifi";

/* In-memory cache of the active credentials. Sized 1 byte over the
 * 802.11 limits because config_get_str writes a NUL terminator. */
static char s_ssid[33];
static char s_psk[65];
static int  s_retries = 0;

/* Read fresh credentials from the registry into out_ssid / out_psk,
 * which must be sized to s_ssid / s_psk respectively. */
static void read_creds(char *out_ssid, char *out_psk)
{
	out_ssid[0] = '\0';
	out_psk[0]  = '\0';
	(void)config_get_str(CFG_WIFI_SSID,     out_ssid, sizeof(s_ssid), NULL);
	(void)config_get_str(CFG_WIFI_PASSWORD, out_psk,  sizeof(s_psk),  NULL);
}

static void apply_creds(const char *ssid, const char *psk)
{
	wifi_config_t wcfg = { 0 };
	strlcpy((char *)wcfg.sta.ssid,     ssid, sizeof(wcfg.sta.ssid));
	strlcpy((char *)wcfg.sta.password, psk,  sizeof(wcfg.sta.password));
	/* Open networks need WIFI_AUTH_OPEN — WPA2 threshold rejects them. */
	wcfg.sta.threshold.authmode = (strlen(psk) > 0)
		? WIFI_AUTH_WPA2_PSK
		: WIFI_AUTH_OPEN;
	ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wcfg));
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
	if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
		if (s_ssid[0]) {
			ESP_LOGI(TAG, "STA started, connecting to \"%s\"", s_ssid);
			esp_wifi_connect();
		} else {
			ESP_LOGI(TAG, "STA started, no SSID set "
			              "(waiting for provisioning)");
		}
	} else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
		net_transport_down(NET_TRANSPORT_WIFI);
		if (!s_ssid[0]) {
			return; /* nothing to retry */
		}
		s_retries++;
		if (s_retries <= CONFIG_ONRP_GW_WIFI_MAX_RETRY) {
			ESP_LOGW(TAG, "disconnect, retry %d/%d",
			         s_retries, CONFIG_ONRP_GW_WIFI_MAX_RETRY);
		} else if (s_retries == CONFIG_ONRP_GW_WIFI_MAX_RETRY + 1) {
			ESP_LOGE(TAG, "exceeded max retry; driver still trying silently");
		}
		esp_wifi_connect();
	} else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
		ip_event_got_ip_t *evt = data;
		const esp_netif_ip_info_t *ip = &evt->ip_info;
		ESP_LOGI(TAG, "got IP    " IPSTR, IP2STR(&ip->ip));
		ESP_LOGI(TAG, "  netmask " IPSTR, IP2STR(&ip->netmask));
		ESP_LOGI(TAG, "  gateway " IPSTR, IP2STR(&ip->gw));
		s_retries = 0;
		net_transport_up(NET_TRANSPORT_WIFI);
	}
}

/* Re-read creds from the registry. If they changed, reconnect the STA;
 * if they were cleared, disconnect. Called both on initial bring-up
 * (with the cache empty) and on every CONFIG_EVENT_COMMITTED. */
static void apply_current_config(bool initial)
{
	char new_ssid[33];
	char new_psk[65];
	read_creds(new_ssid, new_psk);

	bool unchanged = !initial &&
		strcmp(new_ssid, s_ssid) == 0 &&
		strcmp(new_psk,  s_psk)  == 0;
	if (unchanged) {
		ESP_LOGD(TAG, "config commit: wifi creds unchanged");
		return;
	}

	strlcpy(s_ssid, new_ssid, sizeof(s_ssid));
	strlcpy(s_psk,  new_psk,  sizeof(s_psk));
	s_retries = 0;

	if (s_ssid[0] == '\0') {
		ESP_LOGW(TAG, "no SSID — disconnecting");
		esp_wifi_disconnect();
		return;
	}

	ESP_LOGI(TAG, "applying creds: SSID=\"%s\"", s_ssid);
	if (!initial) {
		/* Force re-association with the new credentials. */
		esp_wifi_disconnect();
	}
	apply_creds(s_ssid, s_psk);
	if (!initial) {
		esp_wifi_connect();
	}
	/* On `initial`, esp_wifi_start (called below in
	 * net_wifi_backend_start) will fire WIFI_EVENT_STA_START which
	 * triggers the connect. */
}

static void act_on_config_commit(const TyBusEvent *e)
{
	(void)e;
	apply_current_config(/*initial=*/false);
}

static const TyBusStateTableRow kTable[] = {
	/* state=NULL → match in any state. wifi.c is effectively stateless
	 * from the bus's perspective; it just listens for config commits. */
	{ NULL, CONFIG_EVENT_COMMITTED, NULL, act_on_config_commit, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
	"net.wifi", kTable, TB_TABLE_ROW_COUNT(kTable),
	NULL);

esp_err_t net_wifi_backend_start(void)
{
	esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();
	net_transport_register_netif(NET_TRANSPORT_WIFI, sta_netif);

	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&cfg));

	ESP_ERROR_CHECK(esp_event_handler_instance_register(
		WIFI_EVENT, ESP_EVENT_ANY_ID, &on_event, NULL, NULL));
	ESP_ERROR_CHECK(esp_event_handler_instance_register(
		IP_EVENT, IP_EVENT_STA_GOT_IP, &on_event, NULL, NULL));

	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

	/* Pull initial creds from the registry; sets s_ssid/s_psk and
	 * pushes them into the driver. esp_wifi_start below will then
	 * fire WIFI_EVENT_STA_START which auto-connects iff SSID is set. */
	apply_current_config(/*initial=*/true);

	ESP_ERROR_CHECK(esp_wifi_start());
	tyBusSubscribe(&s_sub);

	if (s_ssid[0]) {
		ESP_LOGI(TAG, "starting STA, SSID=\"%s\"", s_ssid);
	} else {
		ESP_LOGI(TAG, "starting STA, awaiting provisioning");
	}
	return ESP_OK;
}
