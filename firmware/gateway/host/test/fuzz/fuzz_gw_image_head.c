// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/gw_image/gw_image_head.c with random input: the first octets
 * of a host image as the cloud sends it. */

#include <stdlib.h>
#include <string.h>

#include "fuzz_common.h"
#include "modules/gw_image/gw_image_head.h"

#define PROJECT "onrp_gateway_host"

/* Text that goes into a JSON string as it is. */
static void json_safe(const char *s, size_t most)
{
	size_t n = strlen(s);

	FUZZ_CHECK(n <= most);
	for (size_t i = 0; i < n; i++) {
		FUZZ_CHECK(s[i] >= 0x20 && s[i] < 0x7f && s[i] != '"' && s[i] != '\\');
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	uint8_t *head = fuzz_copy(data, size);
	char version[GW_IMAGE_TEXT_MAX + 1U], text[9];
	gw_image_head_t r;

	memset(version, 'x', sizeof(version));
	r = gw_image_head_check(head, size, PROJECT, version);
	FUZZ_CHECK(version[GW_IMAGE_TEXT_MAX] == 'x'); /* nothing behind its room */
	json_safe(version, GW_IMAGE_TEXT_MAX - 1U);
	if (r == GW_IMAGE_HEAD_NOT_AN_IMAGE) {
		FUZZ_CHECK(version[0] == '\0');
	} else {
		FUZZ_CHECK(size >= GW_IMAGE_HEAD_LEN && head[0] == 0xE9);
		/* Taken only with this firmware's name, whole. */
		FUZZ_CHECK((r == GW_IMAGE_HEAD_OK) ==
			   (strncmp((const char *)&head[GW_IMAGE_PROJECT_AT], PROJECT, 32) == 0));
	}
	/* A text field of at most `size` octets, NUL-terminated or not. */
	memset(text, 'x', sizeof(text));
	gw_image_text(text, sizeof(text) - 1U, (const char *)head, size);
	FUZZ_CHECK(text[sizeof(text) - 1U] == 'x');
	json_safe(text, sizeof(text) - 2U);
	free(head);
	return 0;
}
