// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   page_guard.c
 */
#include "page_guard.h"

#include <stddef.h>
#include <string.h>
#include <strings.h>

#define PORT  ":80"
#define LOCAL ".local"
#define HTTP  "http://"

/* The first len characters of host are `own`. */
static bool is(const char *host, size_t len, const char *own)
{
	return own != NULL && own[0] != '\0' && strlen(own) == len &&
	       strncasecmp(host, own, len) == 0;
}

/* len without the ending, if host has it. */
static size_t without(const char *host, size_t len, const char *ending)
{
	size_t n = strlen(ending);

	return len > n && strncasecmp(&host[len - n], ending, n) == 0 ? len - n : len;
}

bool page_guard_host(const char *host, const char *ip, const char *name)
{
	size_t len;

	if (host == NULL) {
		return false;
	}
	len = without(host, strlen(host), PORT);
	return is(host, len, ip) || is(host, without(host, len, LOCAL), name);
}

bool page_guard_origin(const char *origin, const char *host)
{
	if (origin == NULL) {
		return true;
	}
	return host != NULL && host[0] != '\0' && strncasecmp(origin, HTTP, strlen(HTTP)) == 0 &&
	       strcasecmp(&origin[strlen(HTTP)], host) == 0;
}
