// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/*
 * radio_ctrl_gpio.c — direct-GPIO implementation of radio_ctrl (see
 * radio_ctrl.h): the radio's reset on one pin (radio_pins.h). Olimex: the
 * pin is nRESET itself, open drain, low resets. Rev A: the pin switches a
 * transistor that pulls nRESET low, push-pull, high resets. Released, the
 * board keeps the nRF running while the host starts (a pull-up there, a
 * pull-down on the transistor's gate here).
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

#if CONFIG_ONRP_GW_RADIO_RESET_ACTIVE_HIGH
#define RESET_ASSERT  1
#define RESET_MODE    GPIO_MODE_OUTPUT
#else
#define RESET_ASSERT  0
#define RESET_MODE    GPIO_MODE_OUTPUT_OD
#endif
#define RESET_RELEASE (!RESET_ASSERT)

static bool s_configured;

static esp_err_t configure(void)
{
    if (s_configured) {
        return ESP_OK;
    }
    /* Stage the latch at "released" before switching to output so the
     * pad never resets the radio by accident. */
    ESP_RETURN_ON_ERROR(gpio_set_level(RADIO_PIN_RESET, RESET_RELEASE), TAG, "latch");
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << RADIO_PIN_RESET,
        .mode         = RESET_MODE,
        .pull_up_en   = GPIO_PULLUP_DISABLE,   /* the board's */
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
    ESP_RETURN_ON_ERROR(gpio_set_level(RADIO_PIN_RESET, RESET_ASSERT), TAG, "assert");
    vTaskDelay(pdMS_TO_TICKS(RESET_PULSE_MS));
    ESP_RETURN_ON_ERROR(gpio_set_level(RADIO_PIN_RESET, RESET_RELEASE), TAG, "release");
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
    ESP_LOGD(TAG, "hold_for_reboot: the board keeps the reset released");
}
