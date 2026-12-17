// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   cloud_url.c
 */
#include "cloud_url.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define HTTP  "http://"
#define HTTPS "https://"

/* What a host, a port and a path are written with — and nothing that
 * means something in HTML or to a shell. */
static bool allowed(char c)
{
	return isalnum((unsigned char)c) || (c != '\0' && strchr(".-_~:/[]%", c) != NULL);
}

esp_err_t cloud_url_normalise(const char *typed, char *out, size_t cap)
{
	const char *scheme = HTTPS;

	if (typed == NULL || out == NULL || cap == 0U) {
		return ESP_ERR_INVALID_ARG;
	}
	out[0] = '\0';
	while (*typed == ' ' || *typed == '\t') {
		typed++;
	}
	if (strncasecmp(typed, HTTP, strlen(HTTP)) == 0) {
		scheme = HTTP;
		typed += strlen(HTTP);
	} else if (strncasecmp(typed, HTTPS, strlen(HTTPS)) == 0) {
		typed += strlen(HTTPS);
	}

	size_t n = strlen(typed);

	while (n > 0U && (typed[n - 1] == ' ' || typed[n - 1] == '\t' || typed[n - 1] == '\r' ||
			  typed[n - 1] == '\n' || typed[n - 1] == '/')) {
		n--;
	}
	if (n == 0U || (!isalnum((unsigned char)typed[0]) && typed[0] != '[')) {
		return ESP_ERR_INVALID_ARG;
	}
	for (size_t i = 0; i < n; i++) {
		/* "//" further in: another scheme ("ftp://…") or an empty
		 * part of a path. */
		if (!allowed(typed[i]) || (typed[i] == '/' && typed[i + 1] == '/')) {
			return ESP_ERR_INVALID_ARG;
		}
	}

	bool has_path = memchr(typed, '/', n) != NULL;
	int len = snprintf(out, cap, "%s%.*s%s", scheme, (int)n, typed, has_path ? "" : "/api");

	if (len < 0 || (size_t)len >= cap) {
		out[0] = '\0';
		return ESP_ERR_INVALID_ARG;
	}
	return ESP_OK;
}

void cloud_url_host(const char *url, char *out, size_t cap)
{
	const char *p = strstr(url, "://");

	p = p != NULL ? p + 3 : url;

	size_t n = *p == '[' ? strcspn(p, "]") + 1U : strcspn(p, ":/");

	n = n < strlen(p) ? n : strlen(p);
	snprintf(out, cap, "%.*s", (int)n, p);
}

bool cloud_url_is_https(const char *url)
{
	return strncmp(url, HTTPS, strlen(HTTPS)) == 0;
}
