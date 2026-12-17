// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mcuboot_tlv.c
 * @brief  An MCUboot image's hash and version (mcuboot_tlv.h).
 */
#include "mcuboot_tlv.h"

#include <stdio.h>
#include <string.h>

#define IMAGE_MAGIC          0x96f3b83du
#define IMAGE_HEADER_SIZE    32u
#define TLV_INFO_MAGIC       0x6907u /* the unprotected area */
#define TLV_PROT_INFO_MAGIC  0x6908u /* the protected area */
#define TLV_INFO_SIZE        4u      /* magic (2), the area's length (2) */
#define TLV_SHA256           0x10u

static uint16_t le16(const uint8_t *p)
{
	return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int is_image(const uint8_t *img, size_t len)
{
	return len >= IMAGE_HEADER_SIZE && le32(img) == IMAGE_MAGIC;
}

/* The first TLV of @p type in [at, end): 0 and its value's offset, 1
 * none, -1 a TLV that runs past end. */
static int find(const uint8_t *img, size_t at, size_t end, uint16_t type, size_t *val,
		uint16_t *val_len)
{
	while (at < end) {
		if (end - at < TLV_INFO_SIZE) return -1;
		uint16_t t = le16(&img[at]);
		uint16_t l = le16(&img[at + 2u]);

		if (end - at - TLV_INFO_SIZE < l) return -1;
		if (t == type) {
			*val = at + TLV_INFO_SIZE;
			*val_len = l;
			return 0;
		}
		at += TLV_INFO_SIZE + l;
	}
	return 1;
}

int mcuboot_image_hash(const uint8_t *img, size_t len, uint8_t hash[MCUBOOT_HASH_LEN])
{
	size_t off;
	size_t prot;
	size_t val = 0;
	uint16_t val_len = 0;
	int rc = 1;

	if (!is_image(img, len)) return -1;
	off = (size_t)le16(&img[8]) + le32(&img[12]); /* ih_hdr_size + ih_img_size */
	prot = le16(&img[10]);                         /* ih_protect_tlv_size */
	if (off > len || len - off < prot + TLV_INFO_SIZE) return -1;
	if (prot > 0) { /* bootutil_tlv_iter_begin(): its info says the same length */
		if (prot < TLV_INFO_SIZE || le16(&img[off]) != TLV_PROT_INFO_MAGIC ||
		    le16(&img[off + 2u]) != prot) {
			return -1;
		}
		rc = find(img, off + TLV_INFO_SIZE, off + prot, TLV_SHA256, &val, &val_len);
		if (rc < 0) return -1;
	}
	if (rc > 0) { /* not in the protected area: the unprotected one */
		size_t at = off + prot;
		size_t area = le16(&img[at + 2u]);

		if (le16(&img[at]) != TLV_INFO_MAGIC || area < TLV_INFO_SIZE || area > len - at) {
			return -1;
		}
		rc = find(img, at + TLV_INFO_SIZE, at + area, TLV_SHA256, &val, &val_len);
		if (rc != 0) return -1;
	}
	if (val_len != MCUBOOT_HASH_LEN) return -1;
	memcpy(hash, &img[val], MCUBOOT_HASH_LEN);
	return 0;
}

int mcuboot_image_version(const uint8_t *img, size_t len, char *out, size_t cap)
{
	const uint8_t *v;
	uint32_t build;
	int n;

	if (!is_image(img, len)) return -1;
	v = &img[20]; /* ih_ver */
	build = le32(&v[4]);
	if (build != 0) {
		n = snprintf(out, cap, "%u.%u.%u.%lu", v[0], v[1], le16(&v[2]),
			     (unsigned long)build);
	} else {
		n = snprintf(out, cap, "%u.%u.%u", v[0], v[1], le16(&v[2]));
	}
	return n > 0 && (size_t)n < cap ? 0 : -1;
}
