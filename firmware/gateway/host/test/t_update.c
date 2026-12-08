// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* modules/update/update_file.c: the node update file's header and its
 * image ID (TS 103 874-4 4.2, plan 7.1c) — the same file the cloud and
 * onrp_ota.py read. */

#include <string.h>

#include "check.h"
#include "modules/update/update_file.h"

/* A file: the header, then n octets of 0x5a. */
static size_t file(uint8_t *b, size_t n, uint8_t version, uint8_t vtype)
{
	uint16_t id;

	memset(b, 0, UPDATE_HDR_LEN);
	memset(&b[UPDATE_HDR_LEN], 0x5a, n);
	id = update_crc16(0, &b[UPDATE_HDR_LEN], n);
	b[0] = version;
	b[1] = (uint8_t)(n >> 24);
	b[2] = (uint8_t)(n >> 16);
	b[3] = (uint8_t)(n >> 8);
	b[4] = (uint8_t)n;
	b[5] = (uint8_t)(id >> 8);
	b[6] = (uint8_t)id;
	b[7] = vtype;
	b[8] = 0x6f;
	return UPDATE_HDR_LEN + n;
}

int main(void)
{
	static uint8_t b[UPDATE_HDR_LEN + 1000];
	update_hdr_t h;
	size_t total;

	CASE("CRC-16 of TS 103 636-3 6.1.2 is CRC-16/XMODEM: check value 0x31C3");
	CHECK(update_crc16(0, (const uint8_t *)"123456789", 9) == 0x31C3);

	CASE("over pieces it is the same as at once");
	CHECK(update_crc16(update_crc16(0, (const uint8_t *)"1234", 4), (const uint8_t *)"56789", 5) ==
	      0x31C3);

	CASE("a whole file: length, image ID and vendor from the header");
	total = file(b, 1000, 0, UPDATE_VENDOR_UUID);
	CHECK(update_hdr_parse(b, total, &h) == 0);
	CHECK(h.length == 1000);
	CHECK(h.image_id == update_crc16(0, &b[UPDATE_HDR_LEN], 1000));
	CHECK(h.vendor[0] == 0x6f);

	CASE("refused: another header version, a vendor that is no UUID, a wrong length");
	total = file(b, 1000, 1, UPDATE_VENDOR_UUID);
	CHECK(update_hdr_parse(b, total, &h) != 0);
	total = file(b, 1000, 0, 0x03);
	CHECK(update_hdr_parse(b, total, &h) != 0);
	total = file(b, 1000, 0, UPDATE_VENDOR_UUID);
	CHECK(update_hdr_parse(b, total - 1, &h) != 0);
	CHECK(update_hdr_parse(b, 10, &h) != 0);

	return t_result("t_update");
}
