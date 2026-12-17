// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What a test counts with: its cases, and the ones in which a check
 * failed. A test prints only what failed, and one line at the end.
 * For the file with the test's main() only. */

#pragma once

#include <stdio.h>

static const char *t_case = "";
static int t_cases;
static int t_failed;
static int t_case_failed;

/* The next case, in a sentence. */
#define CASE(text) \
	do { \
		t_case = (text); \
		t_case_failed = 0; \
		t_cases++; \
	} while (0)

#define CHECK(cond) \
	do { \
		if (!(cond)) { \
			printf("  FAILED: %s\n          %s (%s:%d)\n", t_case, #cond, __FILE__, __LINE__); \
			t_failed += t_case_failed ? 0 : 1; \
			t_case_failed = 1; \
		} \
	} while (0)

/* The test's last line and its exit code. */
static inline int t_result(const char *name)
{
	printf("%-10s %2d cases, %d failed\n", name, t_cases, t_failed);
	return t_failed != 0 ? 1 : 0;
}
