// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/gw_image/gw_image_head.c: a host image's first octets — the
 * ESP-IDF image header and the application description at 32
 * (esp_app_desc_t) — and its text fields for the events' JSON. */

#include <string.h>

#include "check.h"
#include "modules/gw_image/gw_image_head.h"

#define PROJECT "onrp_gateway_host"

/* The first octets of an image of @p project, version @p version. */
static void head(uint8_t *b, const char *project, const char *version)
{
	memset(b, 0, GW_IMAGE_HEAD_LEN);
	b[0] = 0xE9;                     /* ESP_IMAGE_HEADER_MAGIC */
	b[1] = 6;                        /* segments */
	b[32] = 0x32;                    /* ESP_APP_DESC_MAGIC_WORD, little endian */
	b[33] = 0x54;
	b[34] = 0xcd;
	b[35] = 0xab;
	memcpy(&b[48], version, strnlen(version, 32));
	memcpy(&b[80], project, strnlen(project, 32));
}

int main(void)
{
	uint8_t b[GW_IMAGE_HEAD_LEN];
	char v[GW_IMAGE_TEXT_MAX];
	char t[8];

	CASE("the offsets of esp_app_desc_t's version and project_name");
	CHECK(GW_IMAGE_VERSION_AT == 48 && GW_IMAGE_PROJECT_AT == 80 && GW_IMAGE_HEAD_LEN == 112);

	CASE("this firmware's image: taken, with its version");
	head(b, PROJECT, "0.1.0-12-gabc1234-dirty");
	CHECK(gw_image_head_check(b, sizeof(b), PROJECT, v) == GW_IMAGE_HEAD_OK);
	CHECK(strcmp(v, "0.1.0-12-gabc1234-dirty") == 0);

	CASE("a version of 32 octets without NUL");
	head(b, PROJECT, "0123456789abcdef0123456789abcdef");
	CHECK(gw_image_head_check(b, sizeof(b), PROJECT, v) == GW_IMAGE_HEAD_OK);
	CHECK(strlen(v) == 32 && memcmp(v, "0123456789abcdef", 16) == 0);

	CASE("another firmware's: wrong project, its version still read");
	head(b, "onrp_node", "2.0.0");
	CHECK(gw_image_head_check(b, sizeof(b), PROJECT, v) == GW_IMAGE_HEAD_WRONG_PROJECT);
	CHECK(strcmp(v, "2.0.0") == 0);
	head(b, PROJECT "2", "2.0.0");
	CHECK(gw_image_head_check(b, sizeof(b), PROJECT, v) == GW_IMAGE_HEAD_WRONG_PROJECT);
	head(b, "onrp_gateway", "2.0.0");
	CHECK(gw_image_head_check(b, sizeof(b), PROJECT, v) == GW_IMAGE_HEAD_WRONG_PROJECT);

	CASE("no image: another first octet, no application description, too short");
	head(b, PROJECT, "1.0.0");
	CHECK(gw_image_head_check(b, sizeof(b) - 1, PROJECT, v) == GW_IMAGE_HEAD_NOT_AN_IMAGE);
	b[0] = 0x96;
	CHECK(gw_image_head_check(b, sizeof(b), PROJECT, v) == GW_IMAGE_HEAD_NOT_AN_IMAGE);
	CHECK(v[0] == '\0');
	head(b, PROJECT, "1.0.0");
	b[35] = 0xac;
	CHECK(gw_image_head_check(b, sizeof(b), PROJECT, v) == GW_IMAGE_HEAD_NOT_AN_IMAGE);

	CASE("text for JSON: no '\"', '\\\\' or control characters, at most max, NUL ends it");
	gw_image_text(v, sizeof(v), "1.\"2\\.3\n\x01\x7f-x", 32);
	CHECK(strcmp(v, "1.2.3-x") == 0);
	gw_image_text(v, sizeof(v), "1.2.3\0zz", 32);
	CHECK(strcmp(v, "1.2.3") == 0);
	gw_image_text(v, sizeof(v), "abcdef", 3);
	CHECK(strcmp(v, "abc") == 0);
	gw_image_text(t, sizeof(t), "0123456789", 32);
	CHECK(strcmp(t, "0123456") == 0);

	return t_result("t_head");
}
