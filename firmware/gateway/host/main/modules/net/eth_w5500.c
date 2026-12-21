// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   eth_w5500.c
 * @brief  The gateway board's Ethernet (rev A): a W5500 on SPI2.
 *
 * Pins and clock come from Kconfig (Kconfig.board, Ethernet (W5500 on
 * SPI)): SPI2's own pins (SCLK 12, MOSI 11, MISO 13, CS 10), INT 14, RST
 * 9. The W5500 has no address of its own: it gets the ESP32-S3's Ethernet
 * MAC address from eFuse (ESP_MAC_ETH).
 */
#include "net_internal.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_eth.h"
#include "esp_eth_mac_w5500.h"
#include "esp_eth_phy_w5500.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "sdkconfig.h"

static const char *TAG = "net.eth";

#define W5500_SPI_HOST SPI2_HOST

esp_err_t net_eth_driver_install(esp_eth_handle_t *out)
{
	/* The W5500's INT goes through the GPIO ISR service (the join button
	 * uses it too: whoever comes first installs it). */
	esp_err_t err = gpio_install_isr_service(0);

	if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
		return err;
	}

	const spi_bus_config_t bus = {
		.sclk_io_num   = CONFIG_ONRP_GW_W5500_PIN_SCLK,
		.mosi_io_num   = CONFIG_ONRP_GW_W5500_PIN_MOSI,
		.miso_io_num   = CONFIG_ONRP_GW_W5500_PIN_MISO,
		.quadwp_io_num = -1,
		.quadhd_io_num = -1,
	};
	ESP_RETURN_ON_ERROR(spi_bus_initialize(W5500_SPI_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "SPI bus");

	spi_device_interface_config_t dev = {
		.mode           = 0,
		.clock_speed_hz = CONFIG_ONRP_GW_W5500_SPI_MHZ * 1000 * 1000,
		.queue_size     = 20,
		.spics_io_num   = CONFIG_ONRP_GW_W5500_PIN_CS,
	};
	eth_w5500_config_t w5500 = ETH_W5500_DEFAULT_CONFIG(W5500_SPI_HOST, &dev);
	w5500.base.int_gpio_num = CONFIG_ONRP_GW_W5500_PIN_INT;

	eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
	eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
	phy_cfg.reset_gpio_num   = CONFIG_ONRP_GW_W5500_PIN_RST;

	esp_eth_mac_t *mac = esp_eth_mac_new_w5500(&w5500, &mac_cfg);
	esp_eth_phy_t *phy = esp_eth_phy_new_w5500(&phy_cfg);

	ESP_RETURN_ON_FALSE(mac != NULL && phy != NULL, ESP_FAIL, TAG, "W5500 driver");
	esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(mac, phy);
	ESP_RETURN_ON_ERROR(esp_eth_driver_install(&eth_cfg, out), TAG, "driver install");

	uint8_t addr[6];

	ESP_RETURN_ON_ERROR(esp_read_mac(addr, ESP_MAC_ETH), TAG, "MAC address");
	ESP_RETURN_ON_ERROR(esp_eth_ioctl(*out, ETH_CMD_S_MAC_ADDR, addr), TAG, "set MAC address");

	ESP_LOGI(TAG, "W5500 starting (SPI %d MHz, SCLK=%d MOSI=%d MISO=%d CS=%d INT=%d RST=%d)",
	         CONFIG_ONRP_GW_W5500_SPI_MHZ, CONFIG_ONRP_GW_W5500_PIN_SCLK,
	         CONFIG_ONRP_GW_W5500_PIN_MOSI, CONFIG_ONRP_GW_W5500_PIN_MISO,
	         CONFIG_ONRP_GW_W5500_PIN_CS, CONFIG_ONRP_GW_W5500_PIN_INT,
	         CONFIG_ONRP_GW_W5500_PIN_RST);
	return ESP_OK;
}
