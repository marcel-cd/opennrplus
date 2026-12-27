// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Robustness tests with random input (README.org): what every harness
 * uses. A harness is one program of clang's libFuzzer: it gets octets,
 * hands them to the code it is for and checks what must hold whatever
 * the octets are. A check that fails ends the program like a report of
 * the memory checks does, so libFuzzer keeps the input.
 */

#ifndef ONRP_FUZZ_COMMON_H_
#define ONRP_FUZZ_COMMON_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Prints where and what, then ends the program (abort()). */
void fuzz_fail(const char *file, int line, const char *fmt, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 3, 4), noreturn))
#endif
	;

/* What must hold: FUZZ_CHECK(len <= cap, "length %zu past %zu", len, cap). */
#define FUZZ_CHECK(cond, ...)                                                                      \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fuzz_fail(__FILE__, __LINE__, __VA_ARGS__);                                \
		}                                                                                  \
	} while (0)

/* The n octets at p lie inside the len octets at buf (a decoder's
 * pointer into its input). */
bool fuzz_inside(const uint8_t *buf, size_t len, const uint8_t *p, size_t n);

/* A reader of the input for harnesses that take it apart: past the end
 * it gives 0. */
struct fuzz_in {
	const uint8_t *p;
	size_t len;
	size_t at;
};

static inline size_t fuzz_left(const struct fuzz_in *in)
{
	return in->len - in->at;
}

static inline uint8_t fuzz_u8(struct fuzz_in *in)
{
	return in->at < in->len ? in->p[in->at++] : 0U;
}

static inline uint16_t fuzz_u16(struct fuzz_in *in)
{
	uint16_t hi = fuzz_u8(in);

	return (uint16_t)((hi << 8) | fuzz_u8(in));
}

/* The next n octets (fewer at the end: *n is what there is). */
const uint8_t *fuzz_take(struct fuzz_in *in, size_t *n);

/* ---- The first inputs ----------------------------------------------------------- */

/* `make fuzz-seeds` runs every harness once with FUZZ_SEEDS set to its
 * folder in corpus/: the harness writes valid messages there, made with
 * the stack's own encoders, and ends. LLVMFuzzerInitialize() of a
 * harness: if (fuzz_seeds_wanted()) { ...fuzz_seed()...; fuzz_seeds_done(); } */
bool fuzz_seeds_wanted(void);
/* The file seed-<name> with these octets. */
void fuzz_seed(const char *name, const uint8_t *buf, size_t len);
void fuzz_seeds_done(void)
#if defined(__GNUC__)
	__attribute__((noreturn))
#endif
	;

#endif /* ONRP_FUZZ_COMMON_H_ */
