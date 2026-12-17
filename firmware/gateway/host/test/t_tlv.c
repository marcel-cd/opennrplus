// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/radio_image/mcuboot_tlv.c: an MCUboot image's hash and version,
 * read as MCUboot reads them (bootutil/image.h, tlv.c,
 * boot_serial_get_hash()), from images laid out as imgtool writes them. */

#include <string.h>

#include "check.h"
#include "modules/radio_image/mcuboot_tlv.h"

#define HDR_SIZE 0x200u
#define BODY     1000u

static void le16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
}

static void le32(uint8_t *p, uint32_t v)
{
	le16(p, (uint16_t)v);
	le16(&p[2], (uint16_t)(v >> 16));
}

/* A TLV at b: type, length, value of octets from `from` on. */
static size_t tlv(uint8_t *b, uint16_t type, uint16_t len, uint8_t from)
{
	le16(b, type);
	le16(&b[2], len);
	for (uint16_t i = 0; i < len; i++) b[4 + i] = (uint8_t)(from + i);
	return 4u + len;
}

/* An image: header, body, a protected area (security counter) when asked,
 * the unprotected one (key hash, SHA-256 of sha_len octets 0x10…,
 * ECDSA signature). Its length. */
static size_t image(uint8_t *b, int prot, uint16_t sha_len, uint32_t build)
{
	size_t at = HDR_SIZE + BODY;
	size_t area;
	uint16_t prot_size = prot ? 4u + 8u : 0u;

	memset(b, 0, at);
	le32(b, 0x96f3b83du);
	le16(&b[8], HDR_SIZE);
	le16(&b[10], prot_size);
	le32(&b[12], BODY);
	b[20] = 1;
	b[21] = 2;
	le16(&b[22], 3);
	le32(&b[24], build);
	memset(&b[HDR_SIZE], 0x5a, BODY);
	if (prot) {
		le16(&b[at], 0x6908);
		le16(&b[at + 2], prot_size);
		tlv(&b[at + 4], 0x50, 4, 0x01); /* IMAGE_TLV_SEC_CNT */
		at += prot_size;
	}
	area = 4;
	area += tlv(&b[at + area], 0x01, 32, 0x80);       /* IMAGE_TLV_KEYHASH */
	area += tlv(&b[at + area], 0x10, sha_len, 0x10);  /* IMAGE_TLV_SHA256 */
	area += tlv(&b[at + area], 0x22, 72, 0xc0);       /* IMAGE_TLV_ECDSA_SIG */
	le16(&b[at], 0x6907);
	le16(&b[at + 2], (uint16_t)area);
	return at + area;
}

int main(void)
{
	static uint8_t b[HDR_SIZE + BODY + 400];
	uint8_t want[32];
	uint8_t hash[32];
	char ver[32];
	size_t n;

	for (int i = 0; i < 32; i++) want[i] = (uint8_t)(0x10 + i);

	CASE("the SHA-256 TLV of the unprotected area, version 1.2.3");
	n = image(b, 0, 32, 0);
	CHECK(mcuboot_image_hash(b, n, hash) == 0 && memcmp(hash, want, 32) == 0);
	CHECK(mcuboot_image_version(b, n, ver, sizeof(ver)) == 0 && strcmp(ver, "1.2.3") == 0);

	CASE("behind a protected area; a build number in the version");
	n = image(b, 1, 32, 4);
	memset(hash, 0, sizeof(hash));
	CHECK(mcuboot_image_hash(b, n, hash) == 0 && memcmp(hash, want, 32) == 0);
	CHECK(mcuboot_image_version(b, n, ver, sizeof(ver)) == 0 && strcmp(ver, "1.2.3.4") == 0);

	CASE("the largest version fits 25 octets, not 24");
	b[20] = 255;
	b[21] = 255;
	le16(&b[22], 65535);
	le32(&b[24], 4294967295u);
	CHECK(mcuboot_image_version(b, n, ver, 25) == 0 &&
	      strcmp(ver, "255.255.65535.4294967295") == 0);
	CHECK(mcuboot_image_version(b, n, ver, 24) != 0);

	CASE("no MCUboot image: another magic (the bare zephyr.bin), shorter than its header");
	n = image(b, 0, 32, 0);
	CHECK(mcuboot_image_hash(b, 31, hash) != 0);
	b[0] ^= 1;
	CHECK(mcuboot_image_hash(b, n, hash) != 0);
	CHECK(mcuboot_image_version(b, n, ver, sizeof(ver)) != 0);

	CASE("cut short: in the signature, in the area's info, before the TLVs");
	n = image(b, 0, 32, 0);
	CHECK(mcuboot_image_hash(b, n - 1, hash) != 0);
	CHECK(mcuboot_image_hash(b, HDR_SIZE + BODY + 2, hash) != 0);
	CHECK(mcuboot_image_hash(b, HDR_SIZE + BODY - 1, hash) != 0);

	CASE("a protected area whose info says another length, or none where the header says one");
	n = image(b, 1, 32, 0);
	le16(&b[HDR_SIZE + BODY + 2], 16);
	CHECK(mcuboot_image_hash(b, n, hash) != 0);
	n = image(b, 1, 32, 0);
	le16(&b[10], 0); /* the header says none: 0x6908 is not the unprotected magic */
	CHECK(mcuboot_image_hash(b, n, hash) != 0);

	CASE("a first SHA TLV that is not 32 octets (MCUboot gives no hash then)");
	n = image(b, 0, 48, 0);
	CHECK(mcuboot_image_hash(b, n, hash) != 0);

	CASE("no SHA-256 TLV");
	n = image(b, 0, 32, 0);
	le16(&b[HDR_SIZE + BODY + 4 + 36], 0x11); /* the SHA TLV's type: another one */
	CHECK(mcuboot_image_hash(b, n, hash) != 0);

	return t_result("t_tlv");
}
