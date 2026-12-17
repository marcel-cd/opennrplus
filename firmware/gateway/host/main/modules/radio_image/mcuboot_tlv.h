// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mcuboot_tlv.h
 * @brief  An MCUboot image's hash and version, read from its header and
 *         TLV area as MCUboot reads them (bootutil/image.h, tlv.c;
 *         doc/gateway/update.org, "The image").
 *
 * The header (32 octets, little endian): ih_magic 0x96f3b83d, ih_hdr_size
 * at 8 (2), ih_protect_tlv_size at 10 (2), ih_img_size at 12 (4), ih_ver
 * at 20 (major 1, minor 1, revision 2, build 4). At ih_hdr_size +
 * ih_img_size the protected TLV area (when ih_protect_tlv_size > 0: magic
 * 0x6908 and its length, which is ih_protect_tlv_size), then the
 * unprotected one (magic 0x6907, its length with that info). Each TLV:
 * type (2), length (2), value.
 *
 * Plain C: also in the host tests.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define MCUBOOT_HASH_LEN 32u

/**
 * @brief The image's SHA-256 TLV (type 0x10): the first one in its TLV
 *        areas, as MCUboot's image list takes it for the slot holding the
 *        image (boot_serial_get_hash()).
 * @return 0, or -1: no MCUboot image, a TLV area that runs past @p len,
 *         or a first SHA-256 TLV that is not 32 octets
 */
int mcuboot_image_hash(const uint8_t *img, size_t len, uint8_t hash[MCUBOOT_HASH_LEN]);

/**
 * @brief Its version as MCUboot's image list writes it:
 *        "major.minor.revision", and ".build" when that is not 0.
 * @return 0, or -1: no MCUboot image, or cap too small (25 is enough)
 */
int mcuboot_image_version(const uint8_t *img, size_t len, char *out, size_t cap);
