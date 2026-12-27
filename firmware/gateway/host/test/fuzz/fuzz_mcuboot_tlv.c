// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/radio_image/mcuboot_tlv.c with random input: the radio's image
 * the host carries, its header and TLV areas. */

#include <stdlib.h>
#include <string.h>

#include "fuzz_common.h"
#include "modules/radio_image/mcuboot_tlv.h"

/* `hash` stands somewhere in the image, 32 octets in a row. */
static bool in_image(const uint8_t *img, size_t len, const uint8_t *hash)
{
	for (size_t i = 0; i + MCUBOOT_HASH_LEN <= len; i++) {
		if (memcmp(&img[i], hash, MCUBOOT_HASH_LEN) == 0) {
			return true;
		}
	}
	return false;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	uint8_t *img = fuzz_copy(data, size);
	uint8_t hash[MCUBOOT_HASH_LEN + 1U];
	char version[32], tiny[4];

	memset(hash, 0xA5, sizeof(hash));
	if (mcuboot_image_hash(img, size, hash) == 0) {
		/* A header fits in it, and a TLV area with a hash of 32 octets
		 * (where the header says, be that inside the header itself);
		 * the hash is the image's own octets. */
		FUZZ_CHECK(size >= 32U && size >= 4U + 4U + MCUBOOT_HASH_LEN);
		FUZZ_CHECK(in_image(img, size, hash));
	}
	FUZZ_CHECK(hash[MCUBOOT_HASH_LEN] == 0xA5);

	memset(version, 'x', sizeof(version));
	if (mcuboot_image_version(img, size, version, 25) == 0) {
		FUZZ_CHECK(size >= 32U && strlen(version) < 25U);
		for (size_t i = 0; version[i] != '\0'; i++) {
			FUZZ_CHECK((version[i] >= '0' && version[i] <= '9') || version[i] == '.');
		}
	}
	FUZZ_CHECK(version[25] == 'x');
	/* Room for less than a version takes: said, nothing behind it. */
	memset(tiny, 'x', sizeof(tiny));
	FUZZ_CHECK(mcuboot_image_version(img, size, tiny, sizeof(tiny) - 1U) != 0);
	FUZZ_CHECK(tiny[sizeof(tiny) - 1U] == 'x');
	free(img);
	return 0;
}
