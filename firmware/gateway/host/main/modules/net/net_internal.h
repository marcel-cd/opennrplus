// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file net_internal.h
 * @brief Private API between the net orchestrator and its backends.
 */
#ifndef MOD_NET_INTERNAL_H
#define MOD_NET_INTERNAL_H

#include "esp_err.h"
#include "esp_netif.h"

typedef enum {
	NET_TRANSPORT_WIFI     = 0,
	NET_TRANSPORT_ETH      = 1,
	NET_TRANSPORT_COUNT
} net_transport_t;

/* Backend → orchestrator: report link + IP up. Called when an IP is
 * acquired (DHCP done). */
void net_transport_up(net_transport_t which);

/* Backend → orchestrator: report link or IP lost. */
void net_transport_down(net_transport_t which);

/* Backends register their netif at creation so the orchestrator can pin the
 * default route by an explicit preference (eth > wifi) on every transport
 * change. This overrides the stock esp_netif route_prio — where Wi-Fi
 * (100) wrongly outranks Ethernet (50). */
void net_transport_register_netif(net_transport_t which, esp_netif_t *netif);

/* Backends — implemented in wifi.c / eth.c. Each returns ESP_OK if the
 * backend was started; the orchestrator only calls the ones enabled by
 * Kconfig. */
esp_err_t net_wifi_backend_start(void);
esp_err_t net_eth_backend_start(void);

/* The board's Ethernet driver, installed but not started (eth.c starts
 * it): eth_emac.c (the ESP32's EMAC and a LAN87xx PHY, the Olimex) or
 * eth_w5500.c (a W5500 on SPI, rev A) — main/CMakeLists.txt builds the
 * one of the target. */
#include "esp_eth_driver.h"
esp_err_t net_eth_driver_install(esp_eth_handle_t *out);

#endif /* MOD_NET_INTERNAL_H */
