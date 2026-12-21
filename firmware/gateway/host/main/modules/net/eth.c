// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   eth.c
 * @brief  Ethernet backend for the net orchestrator: the board's driver
 *         (net_eth_driver_install(): eth_emac.c or eth_w5500.c) under one
 *         netif, its link and DHCP events.
 */
#include "net_internal.h"

#include "esp_eth.h"
#include "esp_eth_driver.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"

static const char *TAG = "net.eth";

static esp_netif_t      *s_eth_netif;
static esp_eth_handle_t  s_eth_handle;

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
	if (base == ETH_EVENT) {
		switch (id) {
		case ETHERNET_EVENT_CONNECTED:
			ESP_LOGI(TAG, "link up — starting DHCP");
			break;
		case ETHERNET_EVENT_DISCONNECTED:
			ESP_LOGW(TAG, "link down");
			net_transport_down(NET_TRANSPORT_ETH);
			break;
		case ETHERNET_EVENT_START:
			ESP_LOGI(TAG, "driver started");
			break;
		case ETHERNET_EVENT_STOP:
			ESP_LOGI(TAG, "driver stopped");
			net_transport_down(NET_TRANSPORT_ETH);
			break;
		default:
			break;
		}
	} else if (base == IP_EVENT && id == IP_EVENT_ETH_GOT_IP) {
		ip_event_got_ip_t *evt = data;
		const esp_netif_ip_info_t *ip = &evt->ip_info;
		ESP_LOGI(TAG, "got IP    " IPSTR, IP2STR(&ip->ip));
		ESP_LOGI(TAG, "  netmask " IPSTR, IP2STR(&ip->netmask));
		ESP_LOGI(TAG, "  gateway " IPSTR, IP2STR(&ip->gw));
		net_transport_up(NET_TRANSPORT_ETH);
	}
}

esp_err_t net_eth_backend_start(void)
{
	ESP_ERROR_CHECK(net_eth_driver_install(&s_eth_handle));

	esp_netif_inherent_config_t base = ESP_NETIF_INHERENT_DEFAULT_ETH();
	esp_netif_config_t           ncfg = {
		.base  = &base,
		.stack = ESP_NETIF_NETSTACK_DEFAULT_ETH,
	};
	s_eth_netif = esp_netif_new(&ncfg);
	ESP_ERROR_CHECK(esp_netif_attach(s_eth_netif, esp_eth_new_netif_glue(s_eth_handle)));
	net_transport_register_netif(NET_TRANSPORT_ETH, s_eth_netif);

	ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, &on_event, NULL));
	ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, &on_event, NULL));

	ESP_ERROR_CHECK(esp_eth_start(s_eth_handle));
	return ESP_OK;
}
