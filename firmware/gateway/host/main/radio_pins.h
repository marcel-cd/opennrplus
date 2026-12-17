// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/*
 * Host ↔ radio pin map — Olimex ESP32-POE-WROVER (WROVER-E) to the nRF9151 DK,
 * all on the Olimex UEXT connector. Wiring table and the reasons for
 * each pin: hardware/gateway/README.org.
 *
 * Callers MUST NOT poke the reset line directly — go through
 * modules/radio_ctrl.
 */
#pragma once

#include "sdkconfig.h"

/* UART to the nRF9151 (uart1 remapped to Arduino D2/D3/D6/D7 on the DK). */
#define RADIO_UART_PORT       2
#define RADIO_UART_BAUD       CONFIG_ONRP_GW_RADIO_UART_BAUD

/* TX sits on UEXT 10, away from RX (UEXT 4): on UEXT 3, right next to
 * RX in the flat cable, our TX edges corrupted received frames. */
#define RADIO_PIN_UART_TX     CONFIG_ONRP_GW_RADIO_PIN_TX    /* UEXT 10 → DK P0.07 (nRF RX) */
#define RADIO_PIN_UART_RX     CONFIG_ONRP_GW_RADIO_PIN_RX    /* UEXT 4 ← DK P0.02 */
#define RADIO_PIN_UART_RTS    CONFIG_ONRP_GW_RADIO_PIN_RTS   /* UEXT 3 → DK P0.03 (nRF CTS) */
#define RADIO_PIN_UART_CTS    CONFIG_ONRP_GW_RADIO_PIN_CTS   /* UEXT 5 ← DK P0.06 (nRF RTS) */

/* nRF nRESET: open drain, active low, released = high (2.2k pull-up on
 * the Olimex keeps the nRF running while the ESP32 boots). No boot-strap
 * line: the nRF9151 has none. */
#define RADIO_PIN_RESET       CONFIG_ONRP_GW_RADIO_PIN_RESET /* UEXT 6 → DK RESET */
