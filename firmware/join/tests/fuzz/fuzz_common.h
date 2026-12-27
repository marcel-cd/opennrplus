// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What the robustness tests with random input share (README.org): the
 * check that ends a run, the input taken in pieces, and messages made
 * with the keys a sender has, around a plaintext that comes from the
 * input.
 */

#ifndef FUZZ_COMMON_H_
#define FUZZ_COMMON_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/join/edhoc.h>
#include <onrp/join/oscore.h>

/* What must hold. If it does not, the run ends here and libFuzzer keeps
 * the input. */
#define FUZZ_CHECK(cond) ((cond) ? (void)0 : fuzz_fail(__FILE__, __LINE__, #cond))
void fuzz_fail(const char *file, int line, const char *what);

/* On a loop of the tests' own that runs for every octet: libFuzzer does
 * not follow it (a run would spend most of its time there). */
#define FUZZ_NOT_FOLLOWED __attribute__((no_sanitize("coverage")))

bool fuzz_all_zero(const void *p, size_t n);
/* p[0..n) lies in buf[0..len). */
bool fuzz_inside(const uint8_t *p, size_t n, const uint8_t *buf, size_t len);

/* The stand-in's random numbers from here on (standin_crypto.c). */
void fuzz_random_seed(uint64_t seed);

/*
 * A target's first inputs, made by the target itself: with FUZZ_SEEDS set
 * to a folder (make fuzz-seeds), fuzz_seeds() in LLVMFuzzerInitialize()
 * calls make(), which hands each input to fuzz_seed(), and the program
 * ends. Without it nothing happens.
 */
void fuzz_seeds(void (*make)(void));
void fuzz_seed(const char *name, const uint8_t *p, size_t n);

/* The input, taken from its start. Past its end: zero, and no octets. */
struct fuzz_in {
	const uint8_t *p;
	size_t len, pos;
};
uint8_t fuzz_u8(struct fuzz_in *in);
/* The next n octets, or what is left of them, as a block of exactly that
 * size on the heap: a read or a write past its end is reported. *got: how
 * many. For free(). */
uint8_t *fuzz_take(struct fuzz_in *in, size_t n, size_t *got);
uint8_t *fuzz_block(const uint8_t *p, size_t n);

/*
 * Messages as their sender makes them, with any plaintext. Each returns
 * the length, 0 when it does not fit cap.
 *
 * An OSCORE request under a client's context with the sequence number
 * ssn, and the response under a server's context to the request `bind`
 * names. The plaintext is the code, the options and the payload.
 */
size_t fuzz_seal_request(const struct onrp_oscore *o, uint64_t ssn, const uint8_t token[2],
			 const uint8_t *pt, size_t pt_len, uint8_t *out, size_t cap);
size_t fuzz_seal_response(const struct onrp_oscore *o, const struct onrp_oscore_bind *bind,
			  const uint8_t token[2], const uint8_t *pt, size_t pt_len, uint8_t *out,
			  size_t cap);
/* EDHOC message_3 for the run `half` waits for: any PLAINTEXT_3 under the
 * K_3 that the sender of the run's message_1 can work out too. */
size_t fuzz_seal_msg3(const struct onrp_edhoc_cfg *cfg, const struct onrp_edhoc_half *half,
		      const uint8_t *pt, size_t pt_len, uint8_t *out, size_t cap);
/* EDHOC message_2 to the sender of msg1: any PLAINTEXT_2 from a responder
 * with the ephemeral private key eph_sk. */
size_t fuzz_seal_msg2(const uint8_t *msg1, size_t msg1_len,
		      const uint8_t eph_sk[ONRP_JOIN_P256_LEN], const uint8_t *pt, size_t pt_len,
		      uint8_t *out, size_t cap);

#endif /* FUZZ_COMMON_H_ */
