// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* cloud/cloud_url.c with random input: a cloud's address as a person
 * types it on the setup page, or as an answer in the LAN names it. */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "cloud_url.h"
#include "fuzz_common.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	char *typed = fuzz_text(data, size);
	char url[CLOUD_URL_MAX], again[CLOUD_URL_MAX], host[CLOUD_HOST_MAX], tiny[8];

	memset(url, 'x', sizeof(url));
	if (cloud_url_normalise(typed, url, sizeof(url)) == ESP_OK) {
		size_t n = strlen(url);

		/* A base URL: http or https, a host, a path, and no character
		 * that means something in a page or to a shell. */
		FUZZ_CHECK(n < sizeof(url));
		FUZZ_CHECK(strncmp(url, "http://", 7) == 0 || strncmp(url, "https://", 8) == 0);
		FUZZ_CHECK(cloud_url_is_https(url) == (url[4] == 's'));
		for (size_t i = 0; i < n; i++) {
			FUZZ_CHECK(isalnum((unsigned char)url[i]) ||
				   strchr(".-_~:/[]%", url[i]) != NULL);
		}
		FUZZ_CHECK(strchr(&url[8], '/') != NULL && url[n - 1U] != '/');
		/* What it made is an address as it stands. */
		FUZZ_CHECK(cloud_url_normalise(url, again, sizeof(again)) == ESP_OK);
		FUZZ_CHECK(strcmp(url, again) == 0);
		cloud_url_host(url, host, sizeof(host));
		FUZZ_CHECK(strlen(host) < sizeof(host) && strstr(url, host) != NULL);
	} else {
		FUZZ_CHECK(url[0] == '\0'); /* refused: no half of an address */
	}
	/* Room for less than it needs: refused, nothing written behind it. */
	memset(tiny, 'x', sizeof(tiny));
	FUZZ_CHECK(cloud_url_normalise(typed, tiny, sizeof(tiny) - 1U) != ESP_OK);
	FUZZ_CHECK(tiny[0] == '\0' && tiny[sizeof(tiny) - 1U] == 'x');
	/* The host of any text, also of one that is no address. */
	memset(host, 'x', sizeof(host));
	cloud_url_host(typed, host, sizeof(host));
	FUZZ_CHECK(strlen(host) < sizeof(host));
	free(typed);
	return 0;
}
