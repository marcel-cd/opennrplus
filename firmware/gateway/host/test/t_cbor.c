// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/radio_image/smp_cbor.c: the requests to MCUboot's serial
 * recovery and its answers, octet by octet as its zcbor writes them
 * (boot_serial.c: bs_list(), bs_upload(), bs_rc_rsp()) — indefinite maps
 * and lists, and definite ones of a build with ZCBOR_CANONICAL. */

#include <string.h>

#include "check.h"
#include "modules/radio_image/smp_cbor.h"

/* 32 octets of hash: 0xa0, 0xa1, … */
#define HASH32                                                                              \
	0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, \
		0xae, 0xaf, 0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, \
		0xbb, 0xbc, 0xbd, 0xbe, 0xbf
#define K_IMAGES  0x66, 'i', 'm', 'a', 'g', 'e', 's'
#define K_SLOT    0x64, 's', 'l', 'o', 't'
#define K_HASH    0x64, 'h', 'a', 's', 'h'
#define K_VERSION 0x67, 'v', 'e', 'r', 's', 'i', 'o', 'n'

static int answer(const uint8_t *b, size_t n, smp_answer_t *a)
{
	return smp_cbor_answer(b, n, a);
}

#define ANSWER(a, ...) \
	answer((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}), (a))

int main(void)
{
	static uint8_t data[512];
	static uint8_t out[600];
	static const uint8_t hash[32] = {HASH32};
	smp_answer_t a;
	size_t n;

	for (size_t i = 0; i < sizeof(data); i++) data[i] = (uint8_t)i;

	CASE("the image list's request: {}");
	CHECK(smp_cbor_list(out, sizeof(out)) == 1 && out[0] == 0xa0);
	CHECK(smp_cbor_list(out, 0) == 0);

	CASE("the first upload request: {off: 0, len: 327680, data: 512 octets}");
	n = smp_cbor_upload(out, sizeof(out), 0, data, 512, 327680);
	CHECK(n == 1 + 4 + 1 + 4 + 5 + 5 + 3 + 512);
	CHECK(memcmp(out, (const uint8_t[]){0xa3, 0x63, 'o', 'f', 'f', 0x00, 0x63, 'l', 'e', 'n', 0x1a,
					    0x00, 0x05, 0x00, 0x00, 0x64, 'd', 'a', 't', 'a', 0x59,
					    0x02, 0x00},
		     23) == 0);
	CHECK(memcmp(&out[23], data, 512) == 0);

	CASE("the next ones without len, off as short as it goes");
	n = smp_cbor_upload(out, sizeof(out), 512, data, 512, 327680);
	CHECK(n == 1 + 4 + 3 + 5 + 3 + 512);
	CHECK(memcmp(out, (const uint8_t[]){0xa2, 0x63, 'o', 'f', 'f', 0x19, 0x02, 0x00, 0x64}, 9) == 0);
	n = smp_cbor_upload(out, sizeof(out), 0x10000, data, 16, 0);
	CHECK(memcmp(out, (const uint8_t[]){0xa2, 0x63, 'o', 'f', 'f', 0x1a, 0x00, 0x01, 0x00, 0x00}, 10) == 0);
	CHECK(n == 1 + 4 + 5 + 5 + 1 + 16 && out[15] == 0x50);
	smp_cbor_upload(out, sizeof(out), 23, data, 24, 0);
	CHECK(out[5] == 0x17 && out[11] == 0x58 && out[12] == 24);
	smp_cbor_upload(out, sizeof(out), 24, data, 1, 0);
	CHECK(out[5] == 0x18 && out[6] == 24);

	CASE("too little room for a request: none");
	CHECK(smp_cbor_upload(out, 100, 0, data, 512, 512) == 0);

	CASE("an upload's answer as zcbor writes it: {rc: 0, off: 512}, indefinite");
	CHECK(ANSWER(&a, 0xbf, 0x62, 'r', 'c', 0x00, 0x63, 'o', 'f', 'f', 0x19, 0x02, 0x00, 0xff) == 0);
	CHECK(a.has_rc && a.rc == 0 && a.has_off && a.off == 512 && a.images == 0);

	CASE("an error: {rc: 3}, no off; a negative rc");
	CHECK(ANSWER(&a, 0xbf, 0x62, 'r', 'c', 0x03, 0xff) == 0);
	CHECK(a.has_rc && a.rc == 3 && !a.has_off);
	CHECK(ANSWER(&a, 0xbf, 0x62, 'r', 'c', 0x20, 0xff) == 0);
	CHECK(a.has_rc && a.rc == -1);

	CASE("the image list with its hash: {images: [{slot: 0, hash, version}]}");
	CHECK(ANSWER(&a, 0xbf, K_IMAGES, 0x9f, 0xbf, K_SLOT, 0x00, K_HASH, 0x58, 0x20, HASH32,
		     K_VERSION, 0x65, '1', '.', '2', '.', '3', 0xff, 0xff, 0xff) == 0);
	CHECK(a.images == 1 && a.slot0 && a.slot0_hash && !a.has_rc);
	CHECK(memcmp(a.hash, hash, 32) == 0 && strcmp(a.version, "1.2.3") == 0);

	CASE("definite lengths (ZCBOR_CANONICAL), image numbers, state flags, two slots");
	CHECK(ANSWER(&a, 0xa1, K_IMAGES, 0x82,
		     0xa3, K_SLOT, 0x01, K_HASH, 0x58, 0x20, HASH32, K_VERSION, 0x63, '9', '.', '9',
		     0xa6, 0x65, 'i', 'm', 'a', 'g', 'e', 0x00, 0x68, 'b', 'o', 'o', 't', 'a', 'b',
		     'l', 'e', 0xf5, 0x66, 'a', 'c', 't', 'i', 'v', 'e', 0xf5, K_SLOT, 0x00, K_HASH,
		     0x58, 0x20, HASH32, K_VERSION, 0x67, '1', '.', '2', '.', '3', '.', '4') == 0);
	CHECK(a.images == 2 && a.slot0 && a.slot0_hash && strcmp(a.version, "1.2.3.4") == 0);

	CASE("slot 0 of another image is not ours");
	CHECK(ANSWER(&a, 0xbf, K_IMAGES, 0x9f, 0xbf, 0x65, 'i', 'm', 'a', 'g', 'e', 0x01, K_SLOT,
		     0x00, K_HASH, 0x58, 0x20, HASH32, 0xff, 0xff, 0xff) == 0);
	CHECK(a.images == 1 && !a.slot0);

	CASE("an empty list (no image passes MCUboot's check); no hash; a hash of 48 octets");
	CHECK(ANSWER(&a, 0xbf, K_IMAGES, 0x9f, 0xff, 0xff) == 0);
	CHECK(a.images == 0 && !a.slot0);
	CHECK(ANSWER(&a, 0xbf, K_IMAGES, 0x9f, 0xbf, K_SLOT, 0x00, K_VERSION, 0x61, '1', 0xff, 0xff,
		     0xff) == 0);
	CHECK(a.slot0 && !a.slot0_hash && strcmp(a.version, "1") == 0);
	{
		uint8_t b[80] = {0xa1, K_IMAGES, 0x81, 0xa2, K_SLOT, 0x00, K_HASH, 0x58, 0x30};

		CHECK(answer(b, 23 + 48, &a) == 0 && a.slot0 && !a.slot0_hash);
	}

	CASE("what the check does not read is skipped: tag, float, nested, indefinite string");
	CHECK(ANSWER(&a, 0xbf, 0x61, 'x', 0xc1, 0x1a, 0, 0, 0, 1, 0x61, 'y', 0xfb, 0, 0, 0, 0, 0, 0,
		     0, 0, 0x61, 'z', 0xa1, 0x61, 'k', 0x9f, 0x01, 0x80, 0xff, 0x61, 'w', 0x7f, 0x61,
		     'a', 0x61, 'b', 0xff, 0x63, 'o', 'f', 'f', 0x18, 0x40, 0xff) == 0);
	CHECK(a.has_off && a.off == 64);

	CASE("refused: no map, cut short, a break where a value goes, rc out of int32");
	CHECK(ANSWER(&a, 0x9f, 0xff) != 0);
	CHECK(ANSWER(&a, 0xbf, 0x62, 'r', 'c') != 0);
	CHECK(ANSWER(&a, 0xbf, 0x62, 'r', 'c', 0xff) != 0);
	CHECK(ANSWER(&a, 0xa1, 0x63, 'o', 'f', 'f', 0x19, 0x02) != 0);
	CHECK(ANSWER(&a, 0xbf, 0x62, 'r', 'c', 0x1a, 0x80, 0, 0, 0, 0xff) != 0);
	CHECK(ANSWER(&a, 0xbf, K_IMAGES, 0x9f, 0x01, 0xff, 0xff) != 0);

	return t_result("t_cbor");
}
