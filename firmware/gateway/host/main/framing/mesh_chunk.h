// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * mesh_chunk.h — gateway-side chunk encoder for TF chunked transports.
 *
 * Splits a >184 B logical payload into N TinyFrames, each carrying a
 * 9-byte chunk header inside the TF body. The leaf side has the
 * matching reassembler; this module is the gateway's encoder
 * counterpart.
 *
 * Per-chunk wire layout (inside the TF body):
 *
 *   chunk_flags : u8  bit0=FIRST, bit1=LAST
 *   message_id  : u32 LE
 *   offset      : u32 LE
 *   slice       : ... up to TF_MAX_TSCH_PAYLOAD - 9 bytes
 *
 * Each chunk is shipped via the existing SLIP `'D'` downlink path
 * (mesh_frame v1 + TF wrap + `[eui64][...]` prefix) — i.e. each
 * chunk is one secured-K2 TSCH unicast on the wire.
 *
 * Wire-format constants here MUST match leaf side
 * (`mesh_chunk.c`'s CHUNK_HDR_SIZE / CHUNK_MAX_DATA / flag bits) or
 * the reassembler will mis-frame.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Stream @p payload to @p target_eui64 as N chunked TFs of
 *        type @p tf_type.
 *
 * Builds and SLIP-sends the chunks back-to-back. The leaf's
 * mesh_chunk sink (registered for @p tf_type) reassembles via
 * begin/write/finalize callbacks keyed by @p message_id.
 *
 * @param target_eui64  8-byte EUI-64 (MSB-first) of the destination
 *                      leaf — used as the SLIP-frame address prefix
 *                      that EFR's mesh_downlink hands to
 *                      tsch_send_unicast.
 * @param tf_type       TinyFrame TYPE byte. Must be a chunked TYPE
 *                      the leaf has registered a sink for (today:
 *                      0x11 PROTO_ENVELOPE_CHUNK, 0x12 OTA_RAW_CHUNK,
 *                      0x13 FLOW_BUNDLE_CHUNK).
 * @param message_id    Monotonic message identifier. Per-send unique
 *                      so the leaf's session-tracking aborts a
 *                      previous half-received message correctly when
 *                      a fresh one starts.
 * @param payload       Bytes to chunk.
 * @param len           Length in bytes. @c 0 is treated as a single
 *                      empty FIRST|LAST chunk.
 * @return ESP_OK on success (all chunks accepted by slip_bridge_send).
 *         ESP_ERR_INVALID_ARG — null pointer.
 *         ESP_FAIL            — a slip_bridge_send call returned an
 *                               error mid-stream; reassembly on the
 *                               leaf will time out and abort.
 */
esp_err_t mesh_chunk_send_peer(const uint8_t target_eui64[8],
                               uint8_t  tf_type,
                               uint32_t message_id,
                               const uint8_t *payload,
                               size_t   len);

#ifdef __cplusplus
}
#endif
