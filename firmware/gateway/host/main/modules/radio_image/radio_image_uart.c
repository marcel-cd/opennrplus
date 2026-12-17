// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   radio_image_uart.c
 * @brief  The radio's UART for its check (radio_image_priv.h): UART2 with
 *         the host link's pins, speed and RTS/CTS (radio_pins.h; MCUboot's
 *         serial recovery runs on the same uart1 of the radio). Installed
 *         for the check and deleted after it, before slip_bridge_init()
 *         installs its own.
 */
#include "radio_image_priv.h"

#include "radio_pins.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "radio_image";

#define RX_BUF_SZ  1024
#define TX_BUF_SZ  1024 /* one request: uart_write_bytes() does not wait for it */
#define TX_WAIT_MS 2000

esp_err_t rimg_uart_open(void)
{
	/* As slip_uart.c sets it up (the reasons there). */
	const uart_config_t cfg = {
		.baud_rate           = RADIO_UART_BAUD,
		.data_bits           = UART_DATA_8_BITS,
		.parity              = UART_PARITY_DISABLE,
		.stop_bits           = UART_STOP_BITS_1,
		.flow_ctrl           = UART_HW_FLOWCTRL_CTS_RTS,
		.rx_flow_ctrl_thresh = 100,
		.source_clk          = UART_SCLK_DEFAULT,
	};
	esp_err_t err = uart_driver_install(RADIO_UART_PORT, RX_BUF_SZ, TX_BUF_SZ, 0, NULL,
					    ESP_INTR_FLAG_IRAM);

	if (err == ESP_OK) err = uart_param_config(RADIO_UART_PORT, &cfg);
	if (err == ESP_OK) {
		err = uart_set_pin(RADIO_UART_PORT, RADIO_PIN_UART_TX, RADIO_PIN_UART_RX,
				   RADIO_PIN_UART_RTS, RADIO_PIN_UART_CTS);
	}
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "UART%d: %s", RADIO_UART_PORT, esp_err_to_name(err));
		if (uart_is_driver_installed(RADIO_UART_PORT)) {
			(void)uart_driver_delete(RADIO_UART_PORT);
		}
		return err;
	}
	(void)gpio_set_drive_capability(RADIO_PIN_UART_TX, GPIO_DRIVE_CAP_0);
	(void)gpio_set_drive_capability(RADIO_PIN_UART_RTS, GPIO_DRIVE_CAP_0);
	return ESP_OK;
}

void rimg_uart_close(void)
{
	(void)uart_wait_tx_done(RADIO_UART_PORT, pdMS_TO_TICKS(TX_WAIT_MS));
	(void)uart_driver_delete(RADIO_UART_PORT);
}

bool rimg_uart_tx_idle(void)
{
	return uart_wait_tx_done(RADIO_UART_PORT, 0) == ESP_OK;
}

esp_err_t rimg_uart_send(const char *buf, size_t n)
{
	/* Never more than one request in the TX buffer: a full one would
	 * block uart_write_bytes() for as long as the radio holds its RTS. */
	if (uart_wait_tx_done(RADIO_UART_PORT, pdMS_TO_TICKS(TX_WAIT_MS)) != ESP_OK) {
		return ESP_ERR_TIMEOUT;
	}
	return uart_write_bytes(RADIO_UART_PORT, buf, n) == (int)n ? ESP_OK : ESP_FAIL;
}

bool rimg_uart_msg(smp_rx_t *rx, uint32_t timeout_ms, smp_msg_t *msg)
{
	const int64_t until = esp_timer_get_time() + (int64_t)timeout_ms * 1000;

	/* One octet at a time: a message ends inside what the driver holds,
	 * and its body points into rx until the next octet. MCUboot's answers
	 * are short. */
	for (;;) {
		int64_t left_us = until - esp_timer_get_time();
		uint8_t c;

		if (left_us <= 0) return false;
		if (uart_read_bytes(RADIO_UART_PORT, &c, 1,
				    pdMS_TO_TICKS((uint32_t)((left_us + 999) / 1000))) == 1 &&
		    smp_rx_byte(rx, c, msg)) {
			return true;
		}
	}
}
