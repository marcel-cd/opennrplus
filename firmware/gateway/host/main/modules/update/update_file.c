// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   update_file.c
 * @brief  See update_file.h.
 */
#include "update_file.h"

#include <string.h>

uint16_t update_crc16(uint16_t crc, const uint8_t *p, size_t n)
{
	while (n--) {
		crc ^= (uint16_t)(*p++ << 8);
		for (int i = 0; i < 8; i++) {
			crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
		}
	}
	return crc;
}

int update_hdr_parse(const uint8_t *b, size_t total, update_hdr_t *h)
{
	if (total < UPDATE_HDR_LEN || b[0] != 0u || b[7] != UPDATE_VENDOR_UUID) {
		return -1;
	}
	h->length = ((uint32_t)b[1] << 24) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 8) | b[4];
	h->image_id = (uint16_t)((b[5] << 8) | b[6]);
	memcpy(h->vendor, &b[8], sizeof(h->vendor));
	return h->length == total - UPDATE_HDR_LEN ? 0 : -1;
}
