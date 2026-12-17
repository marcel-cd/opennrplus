// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   framing/jp_relay_cbor.h
 * @brief  CBOR envelope for the CoJP Join Proxy stateless
 *         encapsulation (RFC 9031 §6), carried on the CVG CoJP relay
 *         endpoint (onrp/cvg/ep.h) between a joined node acting as Join
 *         Proxy and the gateway (through routers, doc/stack/mesh.org).
 *
 * Wire format — CBOR map with two integer-keyed entries:
 *
 *   {
 *     1: bstr(8)         // pledge_eui64 (IEEE EUI-64)
 *     2: bstr(N)         // oscore_bytes (the OSCORE-protected CoAP
 *                        // message destined for the JRC / pledge)
 *   }
 *
 * Concrete byte layout for a typical OSCORE message (24..255 B):
 *
 *   a2  01 48 <8B EUI>  02 58 <N> <N bytes OSCORE>
 *
 * The encoder/decoder pair is the symmetric counterpart of the
 * node-side join proxy's codec (zcbor there). On the gateway side we
 * hand-roll the CBOR
 * because the wire shape is rigidly fixed (two integer keys, two
 * byte strings, no nesting, no tags, no floats) — the resulting
 * implementation is ~80 lines and avoids a generic-CBOR dependency.
 * Library choice is independent on each side; the wire format is
 * the contract.
 *
 * Threading: both functions are pure (no globals, no allocations)
 * and safe to call from any task.
 */
#ifndef FRAMING_JP_RELAY_CBOR_H
#define FRAMING_JP_RELAY_CBOR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Length of the IEEE EUI-64 carried in map key 1. */
#define JP_RELAY_EUI64_LEN  8u

/**
 * Encode a JP-relay envelope into @p out.
 *
 * @param out          Output buffer for the CBOR bytes.
 * @param out_size     Capacity of @p out.
 * @param pledge_eui64 8-byte pledge EUI-64 (CBOR map key 1).
 * @param oscore_bytes OSCORE-protected CoAP message (CBOR map key 2);
 *                     may be NULL iff @p oscore_len is 0.
 * @param oscore_len   Length of @p oscore_bytes.
 *
 * @return Positive number of bytes written on success, or a negative
 *         POSIX-style error code:
 *           -EINVAL  null pointer args
 *           -ENOMEM  @p out_size is insufficient for the encoded shape
 *           -EIO     encoder internal error (shouldn't happen for
 *                    valid inputs and adequate buffer size)
 */
int jp_relay_cbor_encode(uint8_t *out, size_t out_size,
                         const uint8_t pledge_eui64[JP_RELAY_EUI64_LEN],
                         const uint8_t *oscore_bytes, size_t oscore_len);

/**
 * Decode a JP-relay envelope.
 *
 * @param cbor             Input CBOR bytes.
 * @param cbor_len         Length of @p cbor.
 * @param pledge_eui64_out Caller-provided 8-byte buffer; filled on
 *                         success with the pledge EUI-64 from map key 1.
 * @param oscore_out       On success, set to a pointer into @p cbor
 *                         (aliased; no copy) at the start of the OSCORE
 *                         bytes from map key 2. Valid for as long as
 *                         @p cbor is valid.
 * @param oscore_len_out   On success, set to the length of the OSCORE
 *                         bytes.
 *
 * @return 0 on success, or a negative POSIX-style error code:
 *           -EINVAL  null pointer args, malformed CBOR, missing key 1
 *                    or key 2, wrong EUI-64 length, or indefinite-
 *                    length byte strings (rejected — the encoder
 *                    never produces them).
 *
 * On failure, @p pledge_eui64_out, @p *oscore_out, and @p *oscore_len_out
 * are left undefined. Unknown map keys (anything other than 1 or 2) are
 * silently skipped to allow future schema extensions.
 */
int jp_relay_cbor_decode(const uint8_t *cbor, size_t cbor_len,
                         uint8_t pledge_eui64_out[JP_RELAY_EUI64_LEN],
                         const uint8_t **oscore_out,
                         size_t *oscore_len_out);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* FRAMING_JP_RELAY_CBOR_H */
