// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* ESP-IDF's log macros for the tests on the PC: silent, so a test's
 * output is its cases; built with -DTEST_LOG they print, indented. */

#pragma once

#include <stdio.h>

#if defined(TEST_LOG)
#define TEST_LOG_LINE(level, tag, fmt, ...) \
	printf("      [%s %s] " fmt "\n", level, tag, ##__VA_ARGS__)
#else
#define TEST_LOG_LINE(level, tag, fmt, ...) \
	do { \
		if (0) { \
			printf("%s" fmt, tag, ##__VA_ARGS__); /* the arguments still checked */ \
		} \
	} while (0)
#endif

#define ESP_LOGE(tag, fmt, ...) TEST_LOG_LINE("E", tag, fmt, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) TEST_LOG_LINE("W", tag, fmt, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) TEST_LOG_LINE("I", tag, fmt, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) TEST_LOG_LINE("D", tag, fmt, ##__VA_ARGS__)
