// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   smp_frame.h
 * @brief  SMP over a serial line, as MCUboot's serial recovery reads and
 *         writes it (boot_serial.c; doc/gateway/update.org, "SMP over
 *         serial").
 *
 * A packet: the length (2, big endian) of what follows, the SMP message —
 * its header (8) and CBOR body — and the CRC-16/XMODEM of the message (2,
 * big endian; over message and CRC it gives 0). All of it in base64, cut
 * every 124 characters so that each line decodes alone: the first line
 * starts with 0x06 0x09, the next ones with 0x04 0x14, each ends with
 * '\n'. The header: op (its low 3 bits; 0 read, 2 write, the answer one
 * more), flags, length of the body (2, BE), group (2, BE), sequence, id.
 *
 * Plain C: also in the host tests.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SMP_HDR_LEN    8u
#define SMP_BODY_AT    (2u + SMP_HDR_LEN)  /* the body in a packet */
#define SMP_OVERHEAD   (SMP_BODY_AT + 2u)  /* length, header, CRC */
#define SMP_LINE_CHARS 124u                /* MCUboot's BOOT_SERIAL_FRAME_MTU */

#define SMP_OP_READ  0u
#define SMP_OP_WRITE 2u

#define SMP_GROUP_IMAGE     1u
#define SMP_ID_IMAGE_LIST   0u /* read: the slots, their hash and version */
#define SMP_ID_IMAGE_UPLOAD 1u /* write: a piece of the image */

/* The room the lines of a packet of n octets take: base64, and per line
 * its two start octets and its '\n'. */
#define SMP_B64_LEN(n)   ((((n) + 2u) / 3u) * 4u)
#define SMP_LINES_LEN(n) \
	(SMP_B64_LEN(n) + 3u * ((SMP_B64_LEN(n) + SMP_LINE_CHARS - 1u) / SMP_LINE_CHARS))

/* A message taken from the line: header and body. */
typedef struct {
	uint8_t        op;    /* low 3 bits of the first octet */
	uint8_t        flags;
	uint16_t       group;
	uint8_t        seq;
	uint8_t        id;
	const uint8_t *body;  /* CBOR; points into the receiver */
	size_t         body_len;
} smp_msg_t;

/**
 * @brief Finish a packet whose CBOR body the caller wrote at
 *        pkt + SMP_BODY_AT: the length before it, the header, the CRC
 *        after it.
 * @return the packet's length, body_len + SMP_OVERHEAD
 */
size_t smp_seal(uint8_t *pkt, uint8_t op, uint16_t group, uint8_t seq, uint8_t id,
		size_t body_len);

/**
 * @brief The lines of a packet of n octets into out.
 * @return their length, or 0 when cap is less than SMP_LINES_LEN(n)
 */
size_t smp_lines(const uint8_t *pkt, size_t n, char *out, size_t cap);

/* base64 (RFC 4648, padded). Encode: returns SMP_B64_LEN(n). Decode: the
 * octets, or -1 for a length that is no multiple of 4, a character that
 * is not base64, or more than cap. */
size_t smp_b64_encode(const uint8_t *in, size_t n, char *out);
int    smp_b64_decode(const char *in, size_t n, uint8_t *out, size_t cap);

/* The receiver: octets from the line in, whole messages out. A line that
 * does not start as a packet's (the radio's own frames, noise) is
 * skipped; a packet whose CRC or length is wrong is dropped. */
#define SMP_RX_LINE_MAX 128u /* 2 + 124 + '\n', as MCUboot's input lines */
#define SMP_RX_PKT_MAX  512u /* MCUboot's answers stay under 200 octets */

typedef struct {
	uint8_t line[SMP_RX_LINE_MAX];
	size_t  line_len;
	bool    line_over; /* longer than a line: skipped to its '\n' */
	uint8_t pkt[SMP_RX_PKT_MAX];
	size_t  pkt_len;   /* decoded so far */
	bool    in_pkt;    /* a first line came, the packet is not whole */
} smp_rx_t;

void smp_rx_reset(smp_rx_t *rx);

/**
 * @brief One octet from the line.
 * @return true when it completed a message with a good CRC: *msg holds
 *         it, its body valid until the next call
 */
bool smp_rx_byte(smp_rx_t *rx, uint8_t c, smp_msg_t *msg);
