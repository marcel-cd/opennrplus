// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   radio_image_priv.h
 * @brief  The parts of the radio's check (radio_image.h): the UART
 *         (radio_image_uart.c) and the requests to MCUboot's serial
 *         recovery (radio_image_smp.c).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "smp_cbor.h"
#include "smp_frame.h"

/* 512 octets of image per upload request (doc/gateway/update.org): with
 * its CBOR, header, length and CRC a packet of about 550 octets — under
 * MCUboot's BOOT_SERIAL_MAX_RECEIVE_SIZE (1024) and in 6 of its
 * BOOT_LINE_BUFS (8) input lines. */
#define RIMG_CHUNK    512u
#define RIMG_BODY_MAX (RIMG_CHUNK + 32u)
#define RIMG_PKT_MAX  (RIMG_BODY_MAX + SMP_OVERHEAD)

/* The check's working memory, on the heap while it runs (the main task's
 * stack is small). */
typedef struct {
	smp_rx_t rx;
	uint8_t  pkt[RIMG_PKT_MAX];
	char     lines[SMP_LINES_LEN(RIMG_PKT_MAX)];
	uint8_t  seq; /* the next request's sequence number */
} rimg_t;

/* ---- radio_image_uart.c: UART2 as the host link has it, for the check
 * only (the host link installs its own driver after it) ---- */
esp_err_t rimg_uart_open(void);
void      rimg_uart_close(void);
/* Everything written has left the UART. */
bool      rimg_uart_tx_idle(void);
/* Writes @p n octets; ESP_ERR_TIMEOUT when what was written before did
 * not leave within 2 s (the radio holds its RTS). */
esp_err_t rimg_uart_send(const char *buf, size_t n);
/* The next whole SMP message from the radio within @p timeout_ms. */
bool      rimg_uart_msg(smp_rx_t *rx, uint32_t timeout_ms, smp_msg_t *msg);

/* ---- radio_image_smp.c ---- */
/* The image list, asked every 50 ms for at most 1 s (right after the
 * radio's reset, while MCUboot waits for a request): false when nothing
 * answered. */
bool rimg_poll_list(rimg_t *w, smp_answer_t *a);
/* The image list once (three tries of 2 s). */
bool rimg_list(rimg_t *w, smp_answer_t *a);
/* The whole image into slot 0: true when MCUboot took all of it; else
 * @p why says where and how it stopped. */
bool rimg_upload(rimg_t *w, const uint8_t *img, size_t len, char *why, size_t why_len);
