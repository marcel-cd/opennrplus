// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   net.c
 * @brief  Net orchestrator. Aggregates Wi-Fi and Ethernet backends and
 *         emits a single NET_UP/NET_DOWN edge to the bus.
 *
 * Edge semantics:
 *   - NET_UP fires when at least one transport has IP and we were
 *     previously fully down.
 *   - NET_DOWN fires when the *last* transport drops.
 *
 * Multiple transports up at the same time = no extra edges. The bus
 * stays NET_UP. Transport identity is opaque to consumers (mqtt etc.).
 */
#include "net.h"
#include "net_internal.h"
#include "bus/events.h"
#include "bus/tybus.h"

#include <stdatomic.h>
#include <stdio.h>
#include "esp_err.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "sdkconfig.h"

static const char *TAG = "net";

static atomic_bool s_link_up[NET_TRANSPORT_COUNT];
static atomic_bool s_published_up;

/* Registered netif per transport (for default-route pinning). */
static esp_netif_t *s_netif[NET_TRANSPORT_COUNT];

/* Default-route preference, highest first: wired beats Wi-Fi. Overrides
 * the stock route_prio. */
static const net_transport_t k_route_pref[] = {
	NET_TRANSPORT_ETH, NET_TRANSPORT_WIFI,
};

static const char *transport_name(net_transport_t t)
{
	switch (t) {
	case NET_TRANSPORT_WIFI:     return "wifi";
	case NET_TRANSPORT_ETH:      return "eth";
	default:                     return "?";
	}
}

static bool any_link_up(void)
{
	for (int i = 0; i < NET_TRANSPORT_COUNT; i++) {
		if (atomic_load(&s_link_up[i])) {
			return true;
		}
	}
	return false;
}

void net_transport_register_netif(net_transport_t which, esp_netif_t *netif)
{
	if (which < NET_TRANSPORT_COUNT) {
		s_netif[which] = netif;
	}
	/* Before the interface starts: its DHCP client says this name, so a
	 * router that keeps its devices' names answers for the gateway — on
	 * a PC without mDNS too. */
	if (netif != NULL && esp_netif_set_hostname(netif, net_hostname()) != ESP_OK) {
		ESP_LOGW(TAG, "the %s interface did not take the name %s", transport_name(which),
		         net_hostname());
	}
}

/* Pin the default route to the highest-preference transport that is up,
 * overriding esp_netif's route_prio-based pick. Idempotent; logs only when
 * the chosen transport changes. Call on every link up/down. */
static void select_and_pin_default_route(void)
{
	static net_transport_t s_pinned = NET_TRANSPORT_COUNT;
	for (size_t i = 0; i < sizeof(k_route_pref) / sizeof(k_route_pref[0]); i++) {
		net_transport_t t = k_route_pref[i];
		if (atomic_load(&s_link_up[t]) && s_netif[t]) {
			esp_netif_set_default_netif(s_netif[t]);
			if (t != s_pinned) {
				ESP_LOGI(TAG, "default route -> %s", transport_name(t));
				s_pinned = t;
			}
			return;
		}
	}
	s_pinned = NET_TRANSPORT_COUNT;   /* nothing up */
}

void net_transport_up(net_transport_t which)
{
	atomic_store(&s_link_up[which], true);
	select_and_pin_default_route();
	if (!atomic_exchange(&s_published_up, true)) {
		ESP_LOGI(TAG, "NET_UP (via %s)", transport_name(which));
		tyBusPublish(NET_EVENT_UP, NULL, 0);
	} else {
		ESP_LOGI(TAG, "%s up (NET already up)", transport_name(which));
	}
}

void net_transport_down(net_transport_t which)
{
	atomic_store(&s_link_up[which], false);
	select_and_pin_default_route();
	if (any_link_up()) {
		ESP_LOGI(TAG, "%s down (other transport still up)",
		         transport_name(which));
		return;
	}
	if (atomic_exchange(&s_published_up, false)) {
		ESP_LOGW(TAG, "NET_DOWN (last transport %s lost)",
		         transport_name(which));
		tyBusPublish(NET_EVENT_DOWN, NULL, 0);
	}
}

const char *net_hostname(void)
{
	static char name[sizeof("onrp-gw-xxxxxx")];
	uint8_t mac[6] = {0};

	if (name[0] == '\0' && esp_read_mac(mac, ESP_MAC_ETH) == ESP_OK) {
		snprintf(name, sizeof(name), "onrp-gw-%02x%02x%02x", mac[3], mac[4], mac[5]);
	}
	return name;
}

bool net_ip_str(char *out, size_t cap)
{
	esp_netif_ip_info_t ip = {0};
	esp_netif_t *netif = esp_netif_get_default_netif();

	if (netif == NULL || esp_netif_get_ip_info(netif, &ip) != ESP_OK || ip.ip.addr == 0U) {
		return false;
	}
	snprintf(out, cap, IPSTR, IP2STR(&ip.ip));
	return true;
}

bool net_is_up(void)
{
	return atomic_load(&s_published_up);
}

esp_err_t net_init(void)
{
	for (int i = 0; i < NET_TRANSPORT_COUNT; i++) {
		atomic_store(&s_link_up[i], false);
	}
	atomic_store(&s_published_up, false);

#if defined(CONFIG_ONRP_GW_TRANSPORT_WIFI) || defined(CONFIG_ONRP_GW_TRANSPORT_BOTH)
	net_wifi_backend_start();
#endif
#if defined(CONFIG_ONRP_GW_TRANSPORT_ETH) || defined(CONFIG_ONRP_GW_TRANSPORT_BOTH)
	net_eth_backend_start();
#endif
	return ESP_OK;
}
