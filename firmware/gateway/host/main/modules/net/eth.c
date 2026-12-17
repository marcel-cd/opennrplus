// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   eth.c
 * @brief  Ethernet (ESP32 internal EMAC + LAN87xx PHY over RMII) backend
 *         for the net orchestrator.
 *
 * Pins come from Kconfig (OpenNR+ Gateway -> Ethernet (EMAC + LAN87xx));
 * the defaults are the Olimex ESP32-POE-WROVER wiring (PHY LAN8710A,
 * address 0, MDC 23, MDIO 18, 50 MHz RMII clock out on GPIO17, PHY
 * power enable on GPIO12).
 */
#include "net_internal.h"

#include "driver/gpio.h"
#include "esp_eth.h"
#include "esp_eth_driver.h"
#include "esp_eth_mac_esp.h"
#include "esp_eth_phy_lan87xx.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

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
	/* The PHY's power (and with it its 50 MHz oscillator on this board)
	 * hangs on a GPIO: switch it on before the EMAC touches SMI. */
#if CONFIG_ONRP_GW_ETH_PIN_PHY_POWER >= 0
	const gpio_config_t pwr = {
		.pin_bit_mask = 1ULL << CONFIG_ONRP_GW_ETH_PIN_PHY_POWER,
		.mode         = GPIO_MODE_OUTPUT,
	};
	ESP_ERROR_CHECK(gpio_config(&pwr));
	ESP_ERROR_CHECK(gpio_set_level(CONFIG_ONRP_GW_ETH_PIN_PHY_POWER, 1));
	vTaskDelay(pdMS_TO_TICKS(10));
#endif

	eth_esp32_emac_config_t emac_cfg = ETH_ESP32_EMAC_DEFAULT_CONFIG();
	emac_cfg.smi_gpio.mdc_num            = CONFIG_ONRP_GW_ETH_PIN_MDC;
	emac_cfg.smi_gpio.mdio_num           = CONFIG_ONRP_GW_ETH_PIN_MDIO;
	emac_cfg.clock_config.rmii.clock_mode = EMAC_CLK_OUT;
	emac_cfg.clock_config.rmii.clock_gpio = CONFIG_ONRP_GW_ETH_PIN_RMII_CLK;

	eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
	eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
	phy_cfg.phy_addr         = CONFIG_ONRP_GW_ETH_PHY_ADDR;
	phy_cfg.reset_gpio_num   = -1;

	esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&emac_cfg, &mac_cfg);
	esp_eth_phy_t *phy = esp_eth_phy_new_lan87xx(&phy_cfg);
	esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(mac, phy);
	ESP_ERROR_CHECK(esp_eth_driver_install(&eth_cfg, &s_eth_handle));
	/* The EMAC takes its MAC address from eFuse (ESP_MAC_ETH). */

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
	ESP_LOGI(TAG, "EMAC + LAN87xx starting (PHY addr %d, MDC=%d MDIO=%d CLK_OUT=%d PWR=%d)",
	         CONFIG_ONRP_GW_ETH_PHY_ADDR,
	         CONFIG_ONRP_GW_ETH_PIN_MDC,
	         CONFIG_ONRP_GW_ETH_PIN_MDIO,
	         CONFIG_ONRP_GW_ETH_PIN_RMII_CLK,
	         CONFIG_ONRP_GW_ETH_PIN_PHY_POWER);
	return ESP_OK;
}
