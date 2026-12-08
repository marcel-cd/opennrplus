// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   update_file.h
 * @brief  The node update file's header and its image ID (plan 7.1c).
 *
 * TS 103 874-4 4.2 (doc/node/update.org, "The update file"): Version (1,
 * 0), Length (4: the software image file after the header), OTA Software
 * Image ID (2: CRC-16 of the software image file), Vendor ID type (1:
 * 0x02, a UUID), Vendor ID (16). Big endian (4.4). Plain C: also in the
 * host tests.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define UPDATE_HDR_LEN   24u
#define UPDATE_VENDOR_UUID 0x02u

typedef struct {
	uint32_t length;   /* the software image file's octets */
	uint16_t image_id; /* its CRC-16 */
	uint8_t  vendor[16];
} update_hdr_t;

/* TS 103 636-3 6.1.2: gCRC16(D) = D^16 + D^12 + D^5 + 1, no initial value
 * (CRC-16/XMODEM). Over pieces: crc 0 first, then the previous result. */
uint16_t update_crc16(uint16_t crc, const uint8_t *p, size_t n);

/* The header of a file of @p total octets: 0, or -1 (not version 0, not
 * a UUID, or a length that is not total - UPDATE_HDR_LEN). */
int update_hdr_parse(const uint8_t *b, size_t total, update_hdr_t *h);
