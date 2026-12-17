// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Included before every file of a test (test/run.sh): what the
 * firmware's C library has and an older PC's may lack. */

#pragma once

#include <stddef.h>
#include <string.h>

/* strlcpy(): in newlib, the BSDs and musl; in glibc from 2.38 on. */
#if defined(__GLIBC__) && !__GLIBC_PREREQ(2, 38)
static inline size_t strlcpy(char *dst, const char *src, size_t cap)
{
	size_t len = strlen(src);

	if (cap > 0) {
		size_t n = len < cap - 1 ? len : cap - 1;

		memcpy(dst, src, n);
		dst[n] = '\0';
	}
	return len;
}
#endif
