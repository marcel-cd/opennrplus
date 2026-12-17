// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_image_head.c
 * @brief  A host image's first octets checked (gw_image_head.h).
 */
#include "gw_image_head.h"

#include <string.h>

#define IMAGE_MAGIC     0xE9u       /* ESP_IMAGE_HEADER_MAGIC */
#define APP_DESC_MAGIC  0xABCD5432u /* ESP_APP_DESC_MAGIC_WORD */

void gw_image_text(char *out, size_t out_size, const char *in, size_t max)
{
	size_t o = 0;

	if (out_size == 0) return;
	for (size_t i = 0; i < max && in[i] != '\0' && o + 1u < out_size; i++) {
		char c = in[i];

		if (c >= 0x20 && c < 0x7f && c != '"' && c != '\\') out[o++] = c;
	}
	out[o] = '\0';
}

gw_image_head_t gw_image_head_check(const uint8_t *head, size_t len, const char *project,
				    char version[GW_IMAGE_TEXT_MAX])
{
	const uint8_t *d = &head[GW_IMAGE_DESC_AT];
	char name[GW_IMAGE_TEXT_MAX];
	uint32_t magic;

	version[0] = '\0';
	if (len < GW_IMAGE_HEAD_LEN || head[0] != IMAGE_MAGIC) return GW_IMAGE_HEAD_NOT_AN_IMAGE;
	magic = (uint32_t)d[0] | (uint32_t)d[1] << 8 | (uint32_t)d[2] << 16 | (uint32_t)d[3] << 24;
	if (magic != APP_DESC_MAGIC) return GW_IMAGE_HEAD_NOT_AN_IMAGE;
	gw_image_text(version, GW_IMAGE_TEXT_MAX, (const char *)&head[GW_IMAGE_VERSION_AT], 32u);
	/* The name as it is (not made printable): it must be the same. */
	memcpy(name, &head[GW_IMAGE_PROJECT_AT], 32u);
	name[32] = '\0';
	return strcmp(name, project) == 0 ? GW_IMAGE_HEAD_OK : GW_IMAGE_HEAD_WRONG_PROJECT;
}
