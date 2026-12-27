// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What the robustness tests with random input share (README.org): a
 * check that stops the run and keeps the input, and a reader that hands
 * the input out piece by piece. */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What must hold for every input. Not so: a line that says which check,
 * then abort(), and libFuzzer writes the input to a file. */
#define FUZZ_CHECK(cond) \
	do { \
		if (!(cond)) { \
			fuzz_failed(#cond, __FILE__, __LINE__); \
		} \
	} while (0)

void fuzz_failed(const char *what, const char *file, int line) __attribute__((noreturn));

/* The input, read from its start. One that is used up gives zeros. */
struct fuzz_in {
	const uint8_t *p;
	size_t left;
};

uint8_t fuzz_u8(struct fuzz_in *in);
uint16_t fuzz_u16(struct fuzz_in *in);
uint32_t fuzz_u32(struct fuzz_in *in);
/* Up to n octets into out; how many there were. */
size_t fuzz_bytes(struct fuzz_in *in, uint8_t *out, size_t n);
/* n octets into out, zeros where the input is used up. */
void fuzz_fill(struct fuzz_in *in, uint8_t *out, size_t n);

/* A copy of len octets on the heap with a NUL after them, exactly that
 * long: the address checker sees every read behind it. free() it. NULL
 * stops the run (no memory). */
char *fuzz_text(const uint8_t *data, size_t len);
/* The same without the NUL: octets as a buffer of exactly len holds them. */
uint8_t *fuzz_copy(const uint8_t *data, size_t len);
