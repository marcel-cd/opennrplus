// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_image_head.h
 * @brief  The first octets of a host image from the cloud: is it one of
 *         this firmware's, and which version (doc/gateway/update.org, "The
 *         image").
 *
 * An ESP-IDF application image starts with its header (magic 0xE9, 24
 * octets) and its first segment's header (8); there, at 32, its
 * application description (esp_app_desc_t): magic 0xABCD5432 (4, little
 * endian), secure_version (4), reserved (8), version (32), project_name
 * (32), … gw_image_rx.c checks these offsets against ESP-IDF's struct.
 *
 * Plain C: also in the host tests.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define GW_IMAGE_DESC_AT      32u
#define GW_IMAGE_VERSION_AT   (GW_IMAGE_DESC_AT + 16u)
#define GW_IMAGE_PROJECT_AT   (GW_IMAGE_VERSION_AT + 32u)
#define GW_IMAGE_HEAD_LEN     (GW_IMAGE_PROJECT_AT + 32u) /* what the check reads */
#define GW_IMAGE_TEXT_MAX     33u                         /* a 32-octet field and NUL */

typedef enum {
	GW_IMAGE_HEAD_OK,
	GW_IMAGE_HEAD_NOT_AN_IMAGE,  /* no image header or application description */
	GW_IMAGE_HEAD_WRONG_PROJECT, /* another firmware's */
} gw_image_head_t;

/**
 * @brief Check the first GW_IMAGE_HEAD_LEN octets of an image.
 * @param head     the image's first octets
 * @param len      how many there are: fewer than GW_IMAGE_HEAD_LEN is
 *                 NOT_AN_IMAGE
 * @param project  this firmware's project_name (esp_app_desc_t)
 * @param version  out: its version as gw_image_text() makes it ("" when it
 *                 is not an image), GW_IMAGE_TEXT_MAX octets
 */
gw_image_head_t gw_image_head_check(const uint8_t *head, size_t len, const char *project,
				    char version[GW_IMAGE_TEXT_MAX]);

/**
 * @brief A text field of an image (up to @p max octets, NUL-terminated or
 *        not) for a JSON string: printable ASCII without '"' and '\'.
 * @param out  GW_IMAGE_TEXT_MAX octets at least when max is 32
 */
void gw_image_text(char *out, size_t out_size, const char *in, size_t max);
