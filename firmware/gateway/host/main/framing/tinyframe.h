// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   tinyframe.h
 * @brief  Minimal TinyFrame-style byte-stream framer with CRC-16.
 *
 * TinyFrame-inspired (https://github.com/MightyPork/TinyFrame) but
 * cut down to fixed widths and a single CRC algorithm so the C is
 * trivial to audit and easy to port to Dart on the app side.
 *
 * Wire format:
 *
 *   ┌──────┬───────────┬─────────┬──────────┬───────────────────┬───────────┐
 *   │ SOF  │ LEN (2 BE)│ TYPE (1)│ ID (2 BE)│ PAYLOAD (LEN B)   │ CRC (2 BE)│
 *   │ 0xAA │           │         │          │                   │           │
 *   └──────┴───────────┴─────────┴──────────┴───────────────────┴───────────┘
 *      1        2          1         2          0..LEN              2
 *
 * - SOF = 0xAA. RX scans for SOF, drops earlier bytes — recovery is
 *   automatic if the link drops a few bytes.
 * - LEN counts payload only (not header, not CRC). Capped at
 *   TF_MAX_PAYLOAD; oversized frames are rejected.
 * - TYPE 1..255. 0 is reserved. 0x10 is reserved for the protobuf
 *   Envelope (the same type on the leaf side).
 * - ID is monotonic per direction, useful for transport-level dedup.
 *   Application-level request/response correlation lives in
 *   Envelope.request_id, not here.
 * - CRC is CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, no reflect,
 *   no xor-out) over LEN || TYPE || ID || PAYLOAD.
 *
 * Threading:
 * - tf_encode() is pure and thread-safe.
 * - tf_next_id() is atomic.
 * - tf_decoder_t is single-stream. Caller owns the buffer, must feed
 *   bytes from one task only.
 */
#ifndef FRAMING_TINYFRAME_H
#define FRAMING_TINYFRAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TF_SOF              0xAAu

/* Wire-overhead breakdown. */
#define TF_HDR_SIZE         6u   /* SOF + LEN(2) + TYPE + ID(2) */
#define TF_CRC_SIZE         2u
#define TF_OVERHEAD         (TF_HDR_SIZE + TF_CRC_SIZE)  /* 8 */

/* Largest allowed payload, in bytes. Frames that announce a longer
 * payload via LEN are rejected. */
#define TF_MAX_PAYLOAD      1024u

/* Reserved type IDs. Keep in sync with the leaf's Envelope dispatch
 * and any future SLIP transport. */
#define TF_TYPE_PROTO_ENVELOPE  0x10u
/* TF_TYPE_ENTITY_STATE = 0x14 (HASS entity state) is retired, as is
 * its protobuf successor (OnrpScreenStateUpdate, Envelope tag 50) —
 * the HASS media-player side channel is gone. See
 * proto/docs/tinyframe-types.md for the canonical registry. */
/* CoJP+OSCORE — opaque OSCORE-wrapped CBOR carrying RFC 9031 Join
 * Request / Response. End-to-end leaf↔cloud; gateway routes by type
 * without parsing the payload.
 *
 *   0x43 — direct between a pledge and a JP (gateway or joined-leaf JP-N).
 *          Payload = OSCORE bytes only. Source EUI-64 of the frame
 *          carries the addressing.
 *   0x44 — JP-Stateless-Encapsulation per RFC 9031 §6, between a
 *          joined-leaf JP-N and the gateway. Used in the multi-hop
 *          case where the pledge isn't in radio range of the
 *          gateway. The frame's link-layer source is the JP-N; the
 *          pledge's actual EUI-64 lives in the envelope.
 *          Payload wire format: CBOR map { 1: bstr(8) pledge_eui64,
 *          2: bstr(N) oscore_bytes }. Symmetric on both directions.
 *          See framing/jp_relay_cbor.{h,c} for the encoder/decoder
 *          pair; the leaf side has a zcbor-backed counterpart.
 *   0x45 — cloud-initiated CoJP management (remote unprovision) between
 *          the gateway and a bonded node, K2-secured both ways.
 *          Payload = OSCORE bytes only (cloud = client, node = server).
 *          Kept apart from 0x43 because a bonded node relays every
 *          0x43 it receives as a JP. See proto/docs/cojp-mgmt.md.
 */
#define TF_TYPE_OSCORE          0x43u
#define TF_TYPE_JP_RELAY        0x44u
#define TF_TYPE_COJP_MGMT       0x45u

/* ---- Encode --------------------------------------------------------- */

/**
 * Encode one frame into @p out.
 *
 * @return number of bytes written (= @p payload_len + TF_OVERHEAD), or
 *         a negative value:
 *           -1 for invalid arguments,
 *           -2 if the output buffer is too small,
 *           -3 if @p payload_len exceeds TF_MAX_PAYLOAD.
 */
int tf_encode(uint8_t type, uint16_t id,
              const uint8_t *payload, size_t payload_len,
              uint8_t *out, size_t out_size);

/* Atomic monotonic frame-ID source. Wraps 16-bit. */
uint16_t tf_next_id(void);

/* ---- Decode --------------------------------------------------------- */

/* Frame-ready callback. The buffer points into the decoder's own
 * storage and is valid only for the duration of the call. Copy if you
 * need to keep it. */
typedef void (*tf_frame_cb_t)(uint8_t type, uint16_t id,
                              const uint8_t *payload, size_t payload_len,
                              void *user);

typedef enum {
	TF_RX_SOF,
	TF_RX_LEN_HI,
	TF_RX_LEN_LO,
	TF_RX_TYPE,
	TF_RX_ID_HI,
	TF_RX_ID_LO,
	TF_RX_PAYLOAD,
	TF_RX_CRC_HI,
	TF_RX_CRC_LO,
} tf_rx_state_t;

typedef struct {
	uint8_t       *buf;        /* caller-owned, ≥ TF_MAX_PAYLOAD bytes */
	size_t         buf_size;
	tf_frame_cb_t  cb;
	void          *user;

	tf_rx_state_t  state;
	uint16_t       expected_len;     /* parsed from LEN field */
	uint16_t       bytes_in_payload; /* progress into payload */
	uint8_t        type;
	uint16_t       id;
	uint16_t       calc_crc;         /* running CRC over LEN..PAYLOAD */
	uint16_t       rx_crc;           /* CRC field from the wire */
} tf_decoder_t;

/**
 * Initialise @p dec. @p buf must be at least TF_MAX_PAYLOAD bytes;
 * larger is fine. Caller owns @p buf for the lifetime of @p dec.
 */
void tf_decoder_init(tf_decoder_t *dec,
                     uint8_t *buf, size_t buf_size,
                     tf_frame_cb_t cb, void *user);

/**
 * Reset @p dec to the SOF-search state. Call this if the underlying
 * stream resyncs (e.g. BLE peer disconnects and reconnects).
 */
void tf_decoder_reset(tf_decoder_t *dec);

/**
 * Feed up to @p len bytes into the decoder. The frame callback may
 * fire zero or more times during this call; partial frames are kept
 * across calls.
 *
 * Frames that fail validation (length cap, CRC mismatch) are silently
 * dropped and the decoder resyncs at the next SOF.
 */
void tf_decoder_feed(tf_decoder_t *dec, const uint8_t *data, size_t len);

/* CRC-16/CCITT-FALSE. Exposed so test code can compute expected CRCs. */
uint16_t tf_crc16_update(uint16_t crc, uint8_t byte);
uint16_t tf_crc16(const uint8_t *data, size_t len);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* FRAMING_TINYFRAME_H */
