// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The error of the flash driver (esp_flash_err.h) that ESP-IDF's NVS
 * looks for: included before its files on the PC (test/run.sh). */

#pragma once

#include "esp_err.h"

#define ESP_ERR_FLASH_OP_FAIL (ESP_ERR_FLASH_BASE + 1)
