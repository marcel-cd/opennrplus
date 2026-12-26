// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The chip's CRC-32 for ESP-IDF's NVS on the PC (flash_sim.c). */

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *buf, uint32_t len);
#ifdef __cplusplus
}
#endif
