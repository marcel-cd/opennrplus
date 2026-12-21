// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   eth_emac.c
 * @brief  The Olimex ESP32-POE-WROVER's Ethernet: the ESP32's internal
 *         EMAC and a LAN87xx PHY over RMII.
 *
 * Pins come from Kconfig (Kconfig.board, Ethernet (EMAC + LAN87xx)): PHY
 * LAN8710A at address 0, MDC 23, MDIO 18, the 50 MHz RMII clock out on
 * GPIO0, the PHY's power on GPIO12.
 */
#include "net_internal.h"

#include "driver/gpio.h"
#include "esp_eth.h"
#include "esp_eth_mac_esp.h"
#include "esp_eth_phy_lan87xx.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "net.eth";

esp_err_t net_eth_driver_install(esp_eth_handle_t *out)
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
	ESP_ERROR_CHECK(esp_eth_driver_install(&eth_cfg, out));
	/* The EMAC takes its MAC address from eFuse (ESP_MAC_ETH). */

	ESP_LOGI(TAG, "EMAC + LAN87xx starting (PHY addr %d, MDC=%d MDIO=%d CLK_OUT=%d PWR=%d)",
	         CONFIG_ONRP_GW_ETH_PHY_ADDR,
	         CONFIG_ONRP_GW_ETH_PIN_MDC,
	         CONFIG_ONRP_GW_ETH_PIN_MDIO,
	         CONFIG_ONRP_GW_ETH_PIN_RMII_CLK,
	         CONFIG_ONRP_GW_ETH_PIN_PHY_POWER);
	return ESP_OK;
}
