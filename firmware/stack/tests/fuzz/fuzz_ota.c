// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the software update's formats (src/ota/ota_msg.c,
 * ota_ctl.c, ota_file.c; TS 103 874-4): the input as a message of the
 * update, as an OTA Control Element, as an OTA file header and as the
 * image file's header in clear. What must hold: a data block lies inside
 * the input; what decodes encodes again to the same length, and that
 * decodes and encodes to the same octets.
 */

#include <errno.h>
#include <string.h>

#include <onrp/ota_msg.h>

#include "fuzz_common.h"

#define MSG_MAX 2048U

static void message(const uint8_t *data, size_t size)
{
	static uint8_t out[MSG_MAX], again[MSG_MAX];
	struct onrp_ota_msg m, m2;
	int r = onrp_ota_msg_decode(data, size, &m);
	int n;

	if (r != 0) {
		FUZZ_CHECK(r == -EMSGSIZE || r == -EBADMSG, "message: error %d", r);
		return;
	}
	FUZZ_CHECK(m.id <= ONRP_OTA_MSG_COMPLETED, "message %u", m.id);
	if (m.data != NULL) {
		FUZZ_CHECK(fuzz_inside(data, size, m.data, m.data_len) && m.data + m.data_len == data + size,
			   "the data block is not the rest of the message");
	} else {
		FUZZ_CHECK(m.data_len == 0, "a length without a data block");
	}
	n = onrp_ota_msg_encode(&m, out, sizeof(out));
	FUZZ_CHECK(n > 0 && (size_t)n <= size && (m.data == NULL || (size_t)n == size),
		   "%zu octets decoded, %d encoded", size, n);
	FUZZ_CHECK(memcmp(out, data, (size_t)n) == 0, "encoded: not the octets that came");
	FUZZ_CHECK(onrp_ota_msg_decode(out, (size_t)n, &m2) == 0 && m2.id == m.id &&
			   m2.process == m.process && m2.image == m.image && m2.length == m.length &&
			   m2.offset == m.offset && m2.cause == m.cause && m2.data_len == m.data_len,
		   "encoded and decoded: another message");
	FUZZ_CHECK(onrp_ota_msg_encode(&m2, again, sizeof(again)) == n &&
			   memcmp(out, again, (size_t)n) == 0,
		   "encoded twice: other octets");
}

static void control(const uint8_t *data, size_t size)
{
	uint8_t out[ONRP_OTA_CTL_MAX], again[ONRP_OTA_CTL_MAX];
	struct onrp_ota_ctl c, c2;
	size_t used = 0, used2 = 0;
	int r = onrp_ota_ctl_decode(data, size, &c, &used);
	int n;

	if (r != 0) {
		FUZZ_CHECK(r == -EMSGSIZE || r == -EBADMSG, "control: error %d", r);
		return;
	}
	FUZZ_CHECK(used <= size && (used == ONRP_OTA_CTL_LEN || used == ONRP_OTA_CTL_MAX),
		   "%zu octets used of %zu", used, size);
	FUZZ_CHECK(c.action <= ONRP_OTA_ACTION_USE, "action %u", c.action);
	n = onrp_ota_ctl_encode(&c, out, sizeof(out));
	FUZZ_CHECK(n == (int)used, "%zu octets decoded, %d encoded", used, n);
	FUZZ_CHECK(onrp_ota_ctl_decode(out, (size_t)n, &c2, &used2) == 0 && used2 == used &&
			   c2.process_id == c.process_id && c2.image_id == c.image_id &&
			   c2.image_len == c.image_len && c2.action == c.action &&
			   c2.has_endpoint == c.has_endpoint && c2.endpoint == c.endpoint,
		   "encoded and decoded: another control");
	FUZZ_CHECK(onrp_ota_ctl_encode(&c2, again, sizeof(again)) == n &&
			   memcmp(out, again, (size_t)n) == 0,
		   "encoded twice: other octets");
}

static void headers(const uint8_t *data, size_t size)
{
	uint8_t out[ONRP_OTA_CLEAR_LEN];
	struct onrp_ota_file_hdr h, h2;
	struct onrp_ota_clear_hdr c, c2;
	int len = onrp_ota_file_hdr_len(data, size);
	int n = onrp_ota_file_hdr_decode(data, size, &h);

	FUZZ_CHECK(len == -EMSGSIZE || len == -EBADMSG ||
			   (len >= (int)ONRP_OTA_FILE_HDR_MIN + 2 && len <= (int)ONRP_OTA_FILE_HDR_UUID),
		   "file header length %d", len);
	if (n >= 0) {
		FUZZ_CHECK(n == len && (size_t)n <= size && h.vendor_len <= ONRP_OTA_VENDOR_MAX,
			   "file header of %d octets in %zu", n, size);
		FUZZ_CHECK(onrp_ota_file_hdr_encode(&h, out, sizeof(out)) == n &&
				   memcmp(out, data, (size_t)n) == 0,
			   "file header encoded: not the octets that came");
		FUZZ_CHECK(onrp_ota_file_hdr_decode(out, (size_t)n, &h2) == n &&
				   h2.length == h.length && h2.image == h.image &&
				   h2.vendor_type == h.vendor_type && h2.vendor_len == h.vendor_len,
			   "file header encoded and decoded: another one");
	} else {
		FUZZ_CHECK(n == -EMSGSIZE || n == -EBADMSG, "file header: error %d", n);
	}
	n = onrp_ota_clear_hdr_decode(data, size, &c);
	if (n >= 0) {
		FUZZ_CHECK(n == (int)ONRP_OTA_CLEAR_LEN && size >= ONRP_OTA_CLEAR_LEN &&
				   c.format == ONRP_OTA_CLEAR_FORMAT,
			   "header in clear of %d octets in %zu", n, size);
		FUZZ_CHECK(onrp_ota_clear_hdr_encode(&c, out, sizeof(out)) == n &&
				   memcmp(out, data, (size_t)n) == 0,
			   "header in clear encoded: not the octets that came");
		FUZZ_CHECK(onrp_ota_clear_hdr_decode(out, (size_t)n, &c2) == n &&
				   c2.image_len == c.image_len && c2.build == c.build,
			   "header in clear encoded and decoded: another one");
	} else {
		FUZZ_CHECK(n == -EMSGSIZE || n == -EBADMSG, "header in clear: error %d", n);
	}
	/* The CRC of the whole is the CRC of its halves, chained. */
	FUZZ_CHECK(onrp_ota_crc16(onrp_ota_crc16(0, data, size / 2U), data + size / 2U, size - size / 2U) ==
			   onrp_ota_crc16(0, data, size),
		   "CRC in two halves");
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	if (size > MSG_MAX) {
		return -1;
	}
	message(data, size);
	control(data, size);
	headers(data, size);
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	static const uint8_t block[] = {0xDE, 0xAD, 0xBE, 0xEF, 1, 2, 3, 4};
	static const char *const names[] = {"available", "start", "first", "failure", "request",
					    "block", "completed"};
	const struct onrp_ota_ctl ctl = {.process_id = 7, .image_id = 0x1234, .image_len = 0x4000,
					 .action = ONRP_OTA_ACTION_USE, .has_endpoint = true,
					 .endpoint = 0x1C74};
	const struct onrp_ota_file_hdr fh = {.length = 0x4000, .image = 0x1234,
					     .vendor_type = ONRP_OTA_VENDOR_UUID,
					     .vendor = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}};
	const struct onrp_ota_clear_hdr ch = {.format = ONRP_OTA_CLEAR_FORMAT, .hw_model = 2, .major = 1,
					      .minor = 2, .revision = 3, .build = 4, .image_len = 0x3F00,
					      .hash = {0xAA}, .nonce = {0xBB}};
	uint8_t out[96];
	int n;

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	for (uint8_t id = ONRP_OTA_MSG_START; id <= ONRP_OTA_MSG_BLOCK; id++) {
		const struct onrp_ota_msg m = {.id = id, .process = 7, .image = 0x1234, .length = 0x4000,
					       .offset = 0x200, .cause = ONRP_OTA_CAUSE_GENERAL,
					       .data = block, .data_len = sizeof(block)};

		fuzz_seed(names[id], out, (size_t)onrp_ota_msg_encode(&m, out, sizeof(out)));
	}
	fuzz_seed("control", out, (size_t)onrp_ota_ctl_encode(&ctl, out, sizeof(out)));
	n = onrp_ota_file_hdr_encode(&fh, out, sizeof(out));
	n += onrp_ota_clear_hdr_encode(&ch, out + n, sizeof(out) - (size_t)n);
	fuzz_seed("file-headers", out, (size_t)n);
	fuzz_seed("header-in-clear", out + ONRP_OTA_FILE_HDR_UUID, ONRP_OTA_CLEAR_LEN);
	fuzz_seeds_done();
}
