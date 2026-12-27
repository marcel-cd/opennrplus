// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/update/update_file.c with random input: the header of a node
 * update file as the cloud sends it, and its CRC over pieces. The input:
 * where the file is cut (1), the file. */

#include <stdlib.h>
#include <string.h>

#include "fuzz_common.h"
#include "modules/update/update_file.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size};
	size_t cut = fuzz_u8(&in);
	uint8_t *file = fuzz_copy(in.p, in.left);
	size_t len = in.left;
	update_hdr_t h, back;

	memset(&h, 0xA5, sizeof(h));
	if (update_hdr_parse(file, len, &h) == 0) {
		uint8_t made[UPDATE_HDR_LEN] = {0, (uint8_t)(h.length >> 24), (uint8_t)(h.length >> 16),
						(uint8_t)(h.length >> 8), (uint8_t)h.length,
						(uint8_t)(h.image_id >> 8), (uint8_t)h.image_id,
						UPDATE_VENDOR_UUID};

		/* Its length is the file's, and the fields written again are
		 * the header's octets. */
		FUZZ_CHECK(len >= UPDATE_HDR_LEN && h.length == len - UPDATE_HDR_LEN);
		memcpy(&made[8], h.vendor, sizeof(h.vendor));
		FUZZ_CHECK(memcmp(made, file, UPDATE_HDR_LEN) == 0);
		FUZZ_CHECK(update_hdr_parse(made, len, &back) == 0 &&
			   back.length == h.length && back.image_id == h.image_id);
		/* One octet less: not a whole file. */
		FUZZ_CHECK(update_hdr_parse(file, len - 1U, &back) != 0);
	}
	/* The CRC over two pieces is the CRC over the whole. */
	cut = len > 0U ? cut % (len + 1U) : 0U;
	FUZZ_CHECK(update_crc16(update_crc16(0, file, cut), &file[cut], len - cut) ==
		   update_crc16(0, file, len));
	free(file);
	return 0;
}
