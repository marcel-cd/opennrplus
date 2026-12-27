// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Included before every file of a test (test/run.sh, test/fuzz): what the
 * firmware's C library has and an older PC's may lack, with a check on
 * its use. */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* strlcpy(): in newlib, the BSDs and musl; in glibc from 2.38 on. The
 * tests take this one on every PC, with a check that neither a C library
 * nor the sanitizers make: the octets written must not overlap the string
 * read (POSIX.1-2024, strlcpy(): undefined then). A copy that does, a
 * string onto itself too, ends the test as a sanitizer's report does. */
static inline size_t test_strlcpy(char *dst, const char *src, size_t cap)
{
	size_t len = strlen(src);

	if (cap > 0) {
		size_t n = len < cap - 1 ? len : cap - 1;

		if ((uintptr_t)dst <= (uintptr_t)src + len &&
		    (uintptr_t)src <= (uintptr_t)dst + n) {
			fprintf(stderr, "strlcpy(): the destination overlaps the source\n");
			abort();
		}
		memcpy(dst, src, n);
		dst[n] = '\0';
	}
	return len;
}
#define strlcpy test_strlcpy
