// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/*
 * radio_ctrl — control of the radio MCU's nRESET (nRF9151 DK).
 *
 * One open-drain GPIO (radio_pins.h). The nRF9151 has no boot-strap
 * line: its firmware comes over the host link's UART instead, from
 * MCUboot's serial recovery, which waits 500 ms after every reset (rule
 * U1, modules/radio_image).
 *
 * Callers (slip_bridge, radio_image, dev_shell) use only this API and
 * never touch the pin directly.
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Configure the reset line. Idempotent.
 *   cold_boot=true  → pulse nRESET low 15 ms, then release.
 *   cold_boot=false → leave an already-running radio untouched (an ESP32
 *                     soft reboot must not tear down a live mesh). */
esp_err_t radio_ctrl_init(bool cold_boot);

/* Pulse nRESET low 15 ms and release it. */
esp_err_t radio_ctrl_reset_pulse(void);

/* Keep the radio running across an ESP32 soft reboot. No-op: the pin
 * goes high-impedance in reset and the board's pull-up keeps nRESET
 * released. */
void radio_ctrl_hold_for_reboot(void);

#ifdef __cplusplus
}
#endif
