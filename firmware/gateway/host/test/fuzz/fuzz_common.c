// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* See fuzz_common.h. */

#include "fuzz_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void fuzz_failed(const char *what, const char *file, int line)
{
	fprintf(stderr, "NOT SO: %s (%s:%d)\n", what, file, line);
	abort();
}

uint8_t fuzz_u8(struct fuzz_in *in)
{
	if (in->left == 0U) {
		return 0;
	}
	in->left--;
	return *in->p++;
}

uint16_t fuzz_u16(struct fuzz_in *in)
{
	uint16_t v = fuzz_u8(in);

	return (uint16_t)(v | fuzz_u8(in) << 8);
}

uint32_t fuzz_u32(struct fuzz_in *in)
{
	uint32_t v = fuzz_u16(in);

	return v | (uint32_t)fuzz_u16(in) << 16;
}

size_t fuzz_bytes(struct fuzz_in *in, uint8_t *out, size_t n)
{
	n = n < in->left ? n : in->left;
	if (n > 0U) {
		memcpy(out, in->p, n);
	}
	in->p += n;
	in->left -= n;
	return n;
}

void fuzz_fill(struct fuzz_in *in, uint8_t *out, size_t n)
{
	size_t got = fuzz_bytes(in, out, n);

	memset(&out[got], 0, n - got);
}

uint8_t *fuzz_copy(const uint8_t *data, size_t len)
{
	uint8_t *b = malloc(len > 0U ? len : 1U);

	FUZZ_CHECK(b != NULL);
	if (len > 0U) {
		memcpy(b, data, len);
	}
	return b;
}

char *fuzz_text(const uint8_t *data, size_t len)
{
	char *s = malloc(len + 1U);

	FUZZ_CHECK(s != NULL);
	if (len > 0U) {
		memcpy(s, data, len);
	}
	s[len] = '\0';
	return s;
}
