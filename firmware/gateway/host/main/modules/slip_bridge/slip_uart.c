// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_uart.c
 * @brief Layer 1 of the radio link: UART2, 1 Mbaud 8N1, RTS/CTS
 *        (radio_pins.h). The esp-idf UART driver holds the RX ring; the
 *        slip_rx task drains it into the SLIP decoder. TX encodes
 *        straight into the driver's TX ring, one frame at a time.
 *
 * No logging from the slip_rx hot path.
 */

#include "slip_priv.h"

#include "radio_pins.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "slip_bridge";

#define SLIP_UART_RX_BUF_SZ  (2 * SLIP_RX_FRAME_MAX)
#define SLIP_UART_TX_BUF_SZ  (2 * SLIP_RX_FRAME_MAX)
#define SLIP_UART_EVENT_QUEUE_DEPTH  32

#define SLIP_RX_TASK_STACK    4096
/* Above lwIP's tcpip task (18). slip_rx never blocks on lwIP. */
#define SLIP_RX_TASK_PRIO    20

static SemaphoreHandle_t s_tx_mutex;
static QueueHandle_t     s_uart_evt_q;

/* ------------------------------------------------------------------ */
/* RX task                                                             */
/* ------------------------------------------------------------------ */

static void
slip_rx_task(void *arg)
{
    (void)arg;

    static struct slip_decoder dec;
    slip_decoder_reset(&dec);

    uint8_t chunk[128];
    uart_event_t evt;

    for (;;) {
        if (xQueueReceive(s_uart_evt_q, &evt, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        switch (evt.type) {
        case UART_DATA: {
            /* All the driver holds, not this event's octets only: an
             * event the full queue had no room for leaves its octets in
             * the driver's buffer, and reading by the events' sizes would
             * keep the stream that much behind for good — in a quiet
             * network the heartbeats then wait there until the radio is
             * reset for missing them. */
            for (;;) {
                int n = uart_read_bytes(RADIO_UART_PORT, chunk, sizeof(chunk), 0);
                if (n <= 0) {
                    break;
                }
                atomic_fetch_add(&slip_cnt.rx_bytes, (uint32_t)n);
                for (int i = 0; i < n; i++) {
                    slip_decoder_push(&dec, chunk[i]);
                }
            }
            break;
        }
        case UART_FIFO_OVF:
        case UART_BUFFER_FULL:
            uart_flush_input(RADIO_UART_PORT);
            xQueueReset(s_uart_evt_q);
            slip_decoder_reset(&dec);
            atomic_fetch_add(&slip_cnt.rx_overflows, 1);
            break;
        default:
            break;
        }
    }
}

esp_err_t
slip_uart_rx_start(void)
{
    /* APP_CPU: away from the Wi-Fi / lwIP / TLS bursts on PRO_CPU. */
    BaseType_t ok = xTaskCreatePinnedToCore(slip_rx_task, "slip_rx",
                                            SLIP_RX_TASK_STACK, NULL,
                                            SLIP_RX_TASK_PRIO, NULL,
                                            APP_CPU_NUM);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

/* ------------------------------------------------------------------ */
/* TX                                                                  */
/* ------------------------------------------------------------------ */

static esp_err_t
write_uart(const uint8_t *buf, size_t len)
{
    int written = uart_write_bytes(RADIO_UART_PORT, buf, len);
    if (written != (int)len) {
        ESP_LOGE(TAG, "uart_write_bytes wanted %u got %d",
                 (unsigned)len, written);
        return ESP_FAIL;
    }
    atomic_fetch_add(&slip_cnt.tx_bytes, (uint32_t)written);
    return ESP_OK;
}

esp_err_t
slip_bridge_send(const uint8_t *data, size_t len)
{
    /* A frame longer than the link's largest: the radio would drop it. */
    if (data == NULL || len == 0 || len > SLIP_FRAME_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_tx_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_tx_mutex, portMAX_DELAY);
    esp_err_t err = slip_encode(data, len, write_uart);
    xSemaphoreGive(s_tx_mutex);
    return err;
}

esp_err_t
slip_uart_tx_init(void)
{
    s_tx_mutex = xSemaphoreCreateMutex();
    return s_tx_mutex != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

/* ------------------------------------------------------------------ */
/* Driver setup                                                        */
/* ------------------------------------------------------------------ */

esp_err_t
slip_uart_setup(void)
{
    const uart_config_t cfg = {
        .baud_rate           = RADIO_UART_BAUD,
        .data_bits           = UART_DATA_8_BITS,
        .parity              = UART_PARITY_DISABLE,
        .stop_bits           = UART_STOP_BITS_1,
        .flow_ctrl           = UART_HW_FLOWCTRL_CTS_RTS,
        .rx_flow_ctrl_thresh = 100,
        .source_clk          = UART_SCLK_DEFAULT,
    };

    /* The event queue wakes slip_rx on every RX batch; the IRAM ISR
     * keeps working while flash is busy (CONFIG_UART_ISR_IN_IRAM). */
    esp_err_t err = uart_driver_install(RADIO_UART_PORT,
                                        SLIP_UART_RX_BUF_SZ,
                                        SLIP_UART_TX_BUF_SZ,
                                        SLIP_UART_EVENT_QUEUE_DEPTH,
                                        &s_uart_evt_q,
                                        ESP_INTR_FLAG_IRAM);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install: %s", esp_err_to_name(err));
        return err;
    }
    if (s_uart_evt_q == NULL) {
        return ESP_ERR_NO_MEM;
    }
    err = uart_param_config(RADIO_UART_PORT, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_param_config: %s", esp_err_to_name(err));
        return err;
    }
    err = uart_set_pin(RADIO_UART_PORT,
                       RADIO_PIN_UART_TX, RADIO_PIN_UART_RX,
                       RADIO_PIN_UART_RTS, RADIO_PIN_UART_CTS);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_pin: %s", esp_err_to_name(err));
        return err;
    }
    /* Weakest drive on our outputs: TX runs next to the radio's TX (our
     * RX) in the UEXT cable, and full-strength edges couple into it at
     * 1 Mbaud. The nRF inputs need no current. */
    (void)gpio_set_drive_capability(RADIO_PIN_UART_TX, GPIO_DRIVE_CAP_0);
    (void)gpio_set_drive_capability(RADIO_PIN_UART_RTS, GPIO_DRIVE_CAP_0);
    /* Wake the ISR early for short frames instead of waiting for the
     * FIFO to fill or a long line-idle. */
    err = uart_set_rx_full_threshold(RADIO_UART_PORT, 20);
    if (err == ESP_OK) {
        err = uart_set_rx_timeout(RADIO_UART_PORT, 2);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart rx thresholds: %s", esp_err_to_name(err));
    }
    return err;
}
