// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Shared checks for the MAC codec tests. The expected octets in the
 * tests are built by hand from the TS 103 636-4 field tables, not from
 * the encoder.
 */

#ifndef ONRP_TEST_MAC_UTIL_H_
#define ONRP_TEST_MAC_UTIL_H_

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

/* A value with all padding bytes zero, so whole structs compare. */
static inline struct onrp_mac_ie_val ie_val(uint8_t type)
{
	struct onrp_mac_ie_val v;

	memset(&v, 0, sizeof(v));
	v.type = type;
	return v;
}

/* in encodes to exactly expect[0..n), decodes back to in, every shorter
 * input is -EMSGSIZE and every shorter output buffer -ENOBUFS. */
static inline void check_ie(const struct onrp_mac_ie_val *in, const uint8_t *expect, size_t n)
{
	uint8_t buf[96];
	struct onrp_mac_ie_val out;

	zassert_equal(onrp_mac_ie_payload_encode(in, NULL, 0), (int)n, "length");
	zassert_equal(onrp_mac_ie_payload_encode(in, buf, sizeof(buf)), (int)n, "encode");
	zassert_mem_equal(buf, expect, n, "octets");
	zassert_equal(onrp_mac_ie_payload_decode(in->type, expect, n, &out), (int)n, "decode");
	zassert_mem_equal(&out, in, sizeof(out), "round trip");
	for (size_t i = 0; i < n; i++) {
		zassert_equal(onrp_mac_ie_payload_decode(in->type, expect, i, &out), -EMSGSIZE,
			      "truncated to %zu", i);
		zassert_equal(onrp_mac_ie_payload_encode(in, buf, i), -ENOBUFS, "cap %zu", i);
	}
}

/* Decoding these octets as type gives err. */
static inline void check_rx_err(uint8_t type, const uint8_t *p, size_t n, int err)
{
	struct onrp_mac_ie_val out;

	zassert_equal(onrp_mac_ie_payload_decode(type, p, n, &out), err);
}

/* Decoding these octets as type succeeds and gives *want. */
static inline void check_rx(uint8_t type, const uint8_t *p, size_t n,
			    const struct onrp_mac_ie_val *want)
{
	struct onrp_mac_ie_val out;

	zassert_equal(onrp_mac_ie_payload_decode(type, p, n, &out), (int)n);
	zassert_mem_equal(&out, want, sizeof(out));
}

#define RX_ERR(type, err, ...)                                                         \
	do {                                                                           \
		const uint8_t _p[] = {__VA_ARGS__};                                     \
		check_rx_err((type), _p, sizeof(_p), (err));                           \
	} while (0)

#endif /* ONRP_TEST_MAC_UTIL_H_ */
