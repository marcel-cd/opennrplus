// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* ESP-IDF's esp_err.h, as much of it as the tested files use: for the
 * tests on the PC (test/run.sh). */

#pragma once

typedef int esp_err_t;

#define ESP_OK                   0
#define ESP_FAIL                 -1
#define ESP_ERR_NO_MEM           0x101
#define ESP_ERR_INVALID_ARG      0x102
#define ESP_ERR_INVALID_STATE    0x103
#define ESP_ERR_INVALID_SIZE     0x104
#define ESP_ERR_NOT_FOUND        0x105
#define ESP_ERR_INVALID_RESPONSE 0x108
#define ESP_ERR_INVALID_VERSION  0x10A
#define ESP_ERR_NOT_FINISHED     0x10C

static inline const char *esp_err_to_name(esp_err_t err)
{
	(void)err;
	return "error";
}
