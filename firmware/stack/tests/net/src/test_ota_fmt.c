// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update's formats, TS 103 874-4 V2.1.1 (<onrp/ota_msg.h>): the
 * messages of clause 6 (Tables 6.2-1 to 6.8-1), the OTA Control Element
 * (Annex A.2), the OTA file header (4.2) and the image ID's CRC (TS 103
 * 636-3 6.1.2), the header in clear (doc/node/update.org); octets built by
 * hand, big-endian (4.4).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/ota_msg.h>

ZTEST(ota_fmt, test_crc16)
{
	/* CRC-16/XMODEM: generator 0x1021, no initial value. */
	zassert_equal(onrp_ota_crc16(0, (const uint8_t *)"123456789", 9), 0x31C3);
	zassert_equal(onrp_ota_crc16(0, NULL, 0), 0);
	/* Chained in pieces as in one. */
	zassert_equal(onrp_ota_crc16(onrp_ota_crc16(0, (const uint8_t *)"1234", 4),
				     (const uint8_t *)"56789", 5),
		      0x31C3);
}

ZTEST(ota_fmt, test_messages)
{
	static const uint8_t data[] = {0xAA, 0xBB, 0xCC};
	struct onrp_ota_msg m, d;
	uint8_t b[32];

	/* 6.2: Message ID 0, Version, OTA Process ID. */
	m = (struct onrp_ota_msg){.id = ONRP_OTA_MSG_AVAILABLE, .process = 7};
	zassert_equal(onrp_ota_msg_encode(&m, b, sizeof(b)), 3);
	zassert_mem_equal(b, ((uint8_t[]){0, 0, 7}), 3);
	/* 6.3: ... OTA Software Image ID (2). */
	m = (struct onrp_ota_msg){.id = ONRP_OTA_MSG_START, .process = 7, .image = 0x1234};
	zassert_equal(onrp_ota_msg_encode(&m, b, sizeof(b)), 5);
	zassert_mem_equal(b, ((uint8_t[]){1, 0, 7, 0x12, 0x34}), 5);
	/* 6.4: ... Length (4), the first block. */
	m = (struct onrp_ota_msg){.id = ONRP_OTA_MSG_FIRST, .process = 7, .image = 0x1234,
				  .length = 0x0001F000, .data = data, .data_len = 3};
	zassert_equal(onrp_ota_msg_encode(&m, b, sizeof(b)), 12);
	zassert_mem_equal(b, ((uint8_t[]){2, 0, 7, 0x12, 0x34, 0, 1, 0xF0, 0, 0xAA, 0xBB, 0xCC}),
			  12);
	zassert_ok(onrp_ota_msg_decode(b, 12, &d));
	zassert_equal(d.length, 0x0001F000);
	zassert_equal(d.data_len, 3);
	zassert_mem_equal(d.data, data, 3);
	/* 6.5: ... Error cause (1); reserved causes refused. */
	m = (struct onrp_ota_msg){.id = ONRP_OTA_MSG_FAILURE, .process = 7, .image = 0x1234,
				  .cause = ONRP_OTA_CAUSE_GENERAL};
	zassert_equal(onrp_ota_msg_encode(&m, b, sizeof(b)), 6);
	zassert_mem_equal(b, ((uint8_t[]){3, 0, 7, 0x12, 0x34, 1}), 6);
	b[5] = 2;
	zassert_equal(onrp_ota_msg_decode(b, 6, &d), -EBADMSG);
	/* 6.6: ... Offset (4). */
	m = (struct onrp_ota_msg){.id = ONRP_OTA_MSG_REQUEST, .process = 7, .image = 0x1234,
				  .offset = 0x0102};
	zassert_equal(onrp_ota_msg_encode(&m, b, sizeof(b)), 9);
	zassert_mem_equal(b, ((uint8_t[]){4, 0, 7, 0x12, 0x34, 0, 0, 1, 2}), 9);
	/* 6.7: ... Offset (4), a block. */
	m = (struct onrp_ota_msg){.id = ONRP_OTA_MSG_BLOCK, .process = 7, .image = 0x1234,
				  .offset = 300, .data = data, .data_len = 2};
	zassert_equal(onrp_ota_msg_encode(&m, b, sizeof(b)), 11);
	zassert_ok(onrp_ota_msg_decode(b, 11, &d));
	zassert_equal(d.id, ONRP_OTA_MSG_BLOCK);
	zassert_equal(d.offset, 300);
	zassert_equal(d.data_len, 2);
	/* 6.8: three octets. */
	m = (struct onrp_ota_msg){.id = ONRP_OTA_MSG_COMPLETED, .process = 9};
	zassert_equal(onrp_ota_msg_encode(&m, b, sizeof(b)), 3);
	zassert_mem_equal(b, ((uint8_t[]){6, 0, 9}), 3);
	/* Unknown, short, no room. */
	zassert_equal(onrp_ota_msg_decode((const uint8_t[]){7, 0, 1}, 3, &d), -EBADMSG);
	zassert_equal(onrp_ota_msg_decode((const uint8_t[]){4, 0, 1, 0, 0}, 5, &d), -EMSGSIZE);
	zassert_equal(onrp_ota_msg_encode(&m, b, 2), -ENOBUFS);
}

ZTEST(ota_fmt, test_control_element)
{
	struct onrp_ota_ctl c = {.process_id = 5, .image_id = 0xBEEF, .image_len = 61498,
				 .action = ONRP_OTA_ACTION_USE};
	struct onrp_ota_ctl d;
	uint8_t b[16];
	size_t used;

	/* Table A.2-1: 10 octets; the delay's octet is 0 (rule O1). */
	zassert_equal(onrp_ota_ctl_encode(&c, b, sizeof(b)), 10);
	zassert_mem_equal(b, ((uint8_t[]){5, 0xBE, 0xEF, 0, 0, 0xF0, 0x3A, 2, 0, 0}), 10);
	zassert_ok(onrp_ota_ctl_decode(b, 10, &d, &used));
	zassert_equal(used, 10);
	zassert_equal(d.image_len, 61498);
	zassert_equal(d.action, ONRP_OTA_ACTION_USE);
	/* Action 3, after a delay: never sent; one received passes the file
	 * on only (action 1), whatever its delay says. */
	c.action = 3;
	zassert_equal(onrp_ota_ctl_encode(&c, b, sizeof(b)), -EINVAL);
	zassert_ok(onrp_ota_ctl_decode(((const uint8_t[]){5, 0xBE, 0xEF, 0, 0, 0xF0, 0x3A, 3, 0x41, 0}),
				       10, &d, &used));
	zassert_equal(d.action, ONRP_OTA_ACTION_DISTRIBUTE);
	c.action = ONRP_OTA_ACTION_USE;
	/* Table A.2-2: the EndPoint extension, bit 0 (0x80), two octets. */
	c.has_endpoint = true;
	c.endpoint = 0xA123;
	zassert_equal(onrp_ota_ctl_encode(&c, b, sizeof(b)), 12);
	zassert_equal(b[9], 0x80);
	zassert_ok(onrp_ota_ctl_decode(b, 12, &d, &used));
	zassert_true(d.has_endpoint);
	zassert_equal(d.endpoint, 0xA123);
	zassert_equal(used, 12);
	zassert_equal(onrp_ota_ctl_decode(b, 11, &d, &used), -EMSGSIZE);
	/* Reserved extension bits are ignored; a reserved action is not. */
	b[9] = 0x01;
	zassert_ok(onrp_ota_ctl_decode(b, 10, &d, &used));
	zassert_false(d.has_endpoint);
	b[7] = 4;
	zassert_equal(onrp_ota_ctl_decode(b, 10, &d, &used), -EBADMSG);
}

ZTEST(ota_fmt, test_file_headers)
{
	struct onrp_ota_file_hdr h = {.length = 1000, .image = 0x55AA,
				      .vendor_type = ONRP_OTA_VENDOR_UUID}, d;
	struct onrp_ota_clear_hdr c = {.format = ONRP_OTA_CLEAR_FORMAT, .hw_model = 65,
				       .major = 1, .minor = 2, .revision = 3, .build = 4,
				       .image_len = 900}, e;
	uint8_t b[96];

	for (int i = 0; i < 16; i++) {
		h.vendor[i] = (uint8_t)(0xA0 + i);
	}
	/* Table 4.2-1: Version, Length (4), Image ID (2), Vendor ID type,
	 * Vendor ID (16 for a UUID). */
	zassert_equal(onrp_ota_file_hdr_encode(&h, b, sizeof(b)), 24);
	zassert_mem_equal(b, ((uint8_t[]){0, 0, 0, 0x03, 0xE8, 0x55, 0xAA, 2, 0xA0}), 9);
	zassert_equal(onrp_ota_file_hdr_len(b, 8), 24);
	zassert_equal(onrp_ota_file_hdr_decode(b, 24, &d), 24);
	zassert_equal(d.length, 1000);
	zassert_equal(d.image, 0x55AA);
	zassert_equal(d.vendor_len, 16);
	zassert_mem_equal(d.vendor, h.vendor, 16);
	zassert_equal(onrp_ota_file_hdr_decode(b, 23, &d), -EMSGSIZE);
	b[7] = 0x04; /* Table 4.2-2: reserved */
	zassert_equal(onrp_ota_file_hdr_len(b, 8), -EBADMSG);
	/* The header in clear: 58 octets, its format checked. */
	zassert_equal(onrp_ota_clear_hdr_encode(&c, b, sizeof(b)), 58);
	zassert_mem_equal(b, ((uint8_t[]){1, 65, 1, 2, 0, 3, 0, 0, 0, 4, 0, 0, 3, 0x84}), 14);
	zassert_equal(onrp_ota_clear_hdr_decode(b, 58, &e), 58);
	zassert_equal(e.hw_model, 65);
	zassert_equal(e.image_len, 900);
	b[0] = 2;
	zassert_equal(onrp_ota_clear_hdr_decode(b, 58, &e), -EBADMSG);
}

ZTEST_SUITE(ota_fmt, NULL, NULL, NULL, NULL, NULL);
