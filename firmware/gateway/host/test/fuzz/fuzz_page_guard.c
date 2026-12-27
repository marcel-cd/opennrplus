// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/setup_page/page_guard.c with random input: the Host and Origin
 * headers of a request, as any browser or program in the LAN sends them.
 * The input: the Host header, a NUL, the Origin header. */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "fuzz_common.h"
#include "modules/setup_page/page_guard.h"

#define IP   "192.168.1.59"
#define NAME "onrp-gw-1a2b3c"

/* host without `ending`, if it ends so: its length. */
static size_t cut(const char *host, size_t len, const char *ending)
{
	size_t n = strlen(ending);

	return len > n && strncasecmp(&host[len - n], ending, n) == 0 ? len - n : len;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	const uint8_t *nul = memchr(data, '\0', size);
	size_t host_len = nul != NULL ? (size_t)(nul - data) : size;
	char *host = fuzz_text(data, host_len);
	char *origin = nul != NULL ? fuzz_text(nul + 1, size - host_len - 1U) : NULL;
	bool own = page_guard_host(host, IP, NAME);

	/* Taken as the gateway's own: it is its address or its name, with
	 * ":80" or ".local" at most — nothing a stranger's name could be. */
	if (own) {
		size_t n = cut(host, strlen(host), ":80");
		size_t m = cut(host, n, ".local");

		FUZZ_CHECK((n == strlen(IP) && strncasecmp(host, IP, n) == 0) ||
			   (m == strlen(NAME) && strncasecmp(host, NAME, m) == 0));
	}
	/* No name and no address of its own: nothing matches. */
	FUZZ_CHECK(!page_guard_host(host, "", ""));
	FUZZ_CHECK(!page_guard_host(NULL, IP, NAME));

	/* A form's Origin: none sent counts; one sent is "http://" and the
	 * Host header, nothing else. */
	FUZZ_CHECK(page_guard_origin(NULL, host));
	if (origin != NULL && page_guard_origin(origin, host)) {
		FUZZ_CHECK(host[0] != '\0' && strlen(origin) == 7U + strlen(host) &&
			   strncasecmp(origin, "http://", 7) == 0 &&
			   strcasecmp(&origin[7], host) == 0);
	}
	if (origin != NULL) {
		FUZZ_CHECK(!page_guard_origin(origin, NULL) && !page_guard_origin(origin, ""));
	}
	free(host);
	free(origin);
	return 0;
}
