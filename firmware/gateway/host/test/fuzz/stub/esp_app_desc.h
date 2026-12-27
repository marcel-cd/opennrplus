// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* ESP-IDF's esp_app_desc.h for the robustness tests on the PC: the
 * running image's version, as much as the tested files read. */

#pragma once

typedef struct {
	char version[32];
} esp_app_desc_t;

const esp_app_desc_t *esp_app_get_description(void);
