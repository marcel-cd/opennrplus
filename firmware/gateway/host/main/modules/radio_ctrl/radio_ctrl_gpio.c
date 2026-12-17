// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/*
 * radio_ctrl_gpio.c — direct-GPIO implementation of radio_ctrl (see
 * radio_ctrl.h): the radio's nRESET on one open-drain ESP32 pin.
 */
#include "modules/radio_ctrl/radio_ctrl.h"
#include "radio_pins.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "radio_ctrl";

#define RESET_PULSE_MS 15

static bool s_configured;

static esp_err_t configure(void)
{
    if (s_configured) {
        return ESP_OK;
    }
    /* Stage the latch high (released) before switching to output so the
     * pad never drives low by accident. */
    ESP_RETURN_ON_ERROR(gpio_set_level(RADIO_PIN_RESET, 1), TAG, "latch");
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << RADIO_PIN_RESET,
        .mode         = GPIO_MODE_OUTPUT_OD,
        .pull_up_en   = GPIO_PULLUP_DISABLE,   /* board has 2.2k */
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "gpio_config");
    s_configured = true;
    return ESP_OK;
}

esp_err_t radio_ctrl_reset_pulse(void)
{
    ESP_RETURN_ON_ERROR(configure(), TAG, "configure");
    ESP_RETURN_ON_ERROR(gpio_set_level(RADIO_PIN_RESET, 0), TAG, "assert");
    vTaskDelay(pdMS_TO_TICKS(RESET_PULSE_MS));
    ESP_RETURN_ON_ERROR(gpio_set_level(RADIO_PIN_RESET, 1), TAG, "release");
    ESP_LOGI(TAG, "radio reset pulsed (%d ms)", RESET_PULSE_MS);
    return ESP_OK;
}

esp_err_t radio_ctrl_init(bool cold_boot)
{
    ESP_RETURN_ON_ERROR(configure(), TAG, "configure");
    if (cold_boot) {
        return radio_ctrl_reset_pulse();
    }
    ESP_LOGI(TAG, "soft reboot — radio kept running");
    return ESP_OK;
}

void radio_ctrl_hold_for_reboot(void)
{
    ESP_LOGD(TAG, "hold_for_reboot: pull-up keeps nRESET released");
}
