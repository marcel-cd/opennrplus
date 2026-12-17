// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   smp_cbor.h
 * @brief  The CBOR bodies of the requests the radio's check sends to
 *         MCUboot's serial recovery and of its answers (boot_serial.c,
 *         bs_list() and bs_upload(); doc/gateway/update.org) — only what
 *         the check needs.
 *
 * Requests are maps of definite length. MCUboot's answers come from
 * zcbor: maps and arrays of indefinite length (0xBF / 0x9F … 0xFF), of
 * definite length in a build with ZCBOR_CANONICAL; both are read, and
 * keys the check does not use are skipped.
 *
 * Plain C: also in the host tests.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SMP_HASH_LEN    32u /* the image's SHA-256, IMAGE_TLV_SHA256 */
#define SMP_VERSION_MAX 25u /* "255.255.65535.4294967295" and its NUL */

/** The image list's request: an empty map. @return its length, 0 if cap is too small */
size_t smp_cbor_list(uint8_t *out, size_t cap);

/**
 * @brief An upload's request: {"off": off, "len": total, "data": n octets}
 *        — "len", the whole image's length, only at off 0, where MCUboot
 *        starts a new upload.
 * @return its length, 0 if cap is too small
 */
size_t smp_cbor_upload(uint8_t *out, size_t cap, uint32_t off, const uint8_t *data, size_t n,
		       uint32_t total);

/* What an answer said. */
typedef struct {
	bool     has_rc;     /* "rc": an error (an upload's answer always has one) */
	int32_t  rc;
	bool     has_off;    /* "off": where the upload goes on */
	uint32_t off;
	unsigned images;     /* entries in "images" (the image list) */
	bool     slot0;      /* one of them is slot 0 of image 0 */
	bool     slot0_hash; /* with its hash (BOOT_SERIAL_IMG_GRP_HASH) */
	uint8_t  hash[SMP_HASH_LEN];
	char     version[SMP_VERSION_MAX]; /* "" when it had none */
} smp_answer_t;

/**
 * @brief Read an answer's body.
 * @return 0, or -1: not a map, or broken
 */
int smp_cbor_answer(const uint8_t *b, size_t n, smp_answer_t *a);
