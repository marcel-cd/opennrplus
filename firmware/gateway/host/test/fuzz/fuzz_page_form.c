// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/setup_page/setup_page_req.c and setup_page_multipart.c with
 * random input: a request to the setup page as any browser or program in
 * the LAN sends it — its headers, a form's body that comes in pieces or
 * breaks off, URL-encoded text, a form with a file.
 *
 * The input: the method and the socket (1), the length the request
 * claims (2), the size of the body's pieces (1), three headers — Host,
 * Origin, Content-Type — each a length (1; 255: not sent) and its text,
 * then the body. */

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fuzz_common.h"
#include "lwip/sockets.h"
#include "modules/net/net.h"
#include "modules/setup_page/page_guard.h"
#include "modules/setup_page/setup_page_priv.h"

#define NAME "onrp-gw-1a2b3c"

static int s_fd[3]; /* from 127.0.0.1, from ::1, from an IPv4 browser on an IPv6 socket */
static const char *const s_ip[3] = {"127.0.0.1", "[::1]", "127.0.0.1"};

const char *net_hostname(void)
{
	return NAME;
}

/* ---- the server, as the tested files call it ---- */

static const char *header_of(const httpd_req_t *r, const char *field)
{
	return strcmp(field, "Host") == 0 ? r->host
	       : strcmp(field, "Origin") == 0 ? r->origin
	       : strcmp(field, "Content-Type") == 0 ? r->type : NULL;
}

size_t httpd_req_get_hdr_value_len(httpd_req_t *r, const char *field)
{
	const char *v = header_of(r, field);

	return v != NULL ? strlen(v) : 0U;
}

esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *field, char *val, size_t cap)
{
	const char *v = header_of(r, field);

	if (v == NULL) {
		return ESP_ERR_NOT_FOUND;
	}
	return strlcpy(val, v, cap) < cap ? ESP_OK : ESP_ERR_HTTPD_RESULT_TRUNC;
}

int httpd_req_recv(httpd_req_t *r, char *buf, size_t len)
{
	size_t n = len < r->piece ? len : r->piece;

	n = n < r->left ? n : r->left;
	if (n == 0U) {
		return 0; /* the connection went */
	}
	memcpy(buf, r->body, n);
	r->body += n;
	r->left -= n;
	return (int)n;
}

int httpd_req_to_sockfd(httpd_req_t *r)
{
	return r->fd;
}

/* A UDP socket that names both ends, as a connection does. */
static int pair(int family, const char *to)
{
	struct sockaddr_in6 a6 = {.sin6_family = AF_INET6, .sin6_port = htons(9)};
	struct sockaddr_in a4 = {.sin_family = AF_INET, .sin_port = htons(9)};
	int fd = socket(family, SOCK_DGRAM, 0);
	int rc = family == AF_INET6 ? inet_pton(AF_INET6, to, &a6.sin6_addr)
				    : inet_pton(AF_INET, to, &a4.sin_addr);

	FUZZ_CHECK(fd >= 0 && rc == 1);
	rc = family == AF_INET6 ? connect(fd, (struct sockaddr *)&a6, sizeof(a6))
				: connect(fd, (struct sockaddr *)&a4, sizeof(a4));
	FUZZ_CHECK(rc == 0);
	return fd;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	(void)argc;
	(void)argv;
	s_fd[0] = pair(AF_INET, "127.0.0.1");
	s_fd[1] = pair(AF_INET6, "::1");
	s_fd[2] = pair(AF_INET6, "::ffff:127.0.0.1");
	return 0;
}

/* A header: NULL when the request has none. */
static char *header(struct fuzz_in *in)
{
	uint8_t text[200], len = fuzz_u8(in);

	return len == 255U ? NULL : fuzz_text(text, fuzz_bytes(in, text, len % sizeof(text)));
}

/* A form's body read into a buffer of `cap`, and its text decoded. */
static void form(httpd_req_t *req, const char *body, size_t len, size_t cap)
{
	char *buf = malloc(cap);

	FUZZ_CHECK(buf != NULL);
	req->body = body;
	req->left = len;
	if (setup_page_body(req, buf, cap)) {
		size_t n = req->content_len, was;

		/* All of it, as it came, with a NUL behind it. */
		FUZZ_CHECK(n < cap && n <= len && memcmp(buf, body, n) == 0 && buf[n] == '\0');
		was = strlen(buf);
		setup_page_form_decode(buf);
		FUZZ_CHECK(strlen(buf) <= was); /* decoded in place: never longer */
	} else {
		FUZZ_CHECK(req->content_len >= cap || req->content_len > len || req->piece == 0U);
	}
	free(buf);
}

/* A form with a file: a part lies inside the body. */
static void parts(httpd_req_t *req, const char *body, size_t len)
{
	static const char *const name[] = {"file", "pass", "a\"b"};
	char boundary[80 + 1];
	setup_page_part_t p;

	boundary[80] = 'x';
	if (!setup_page_boundary(req, boundary, 80)) {
		return;
	}
	FUZZ_CHECK(boundary[80] == 'x' && strlen(boundary) > 2U && strlen(boundary) < 80U &&
		   strncmp(boundary, "--", 2) == 0);
	for (size_t i = 0; i < sizeof(name) / sizeof(name[0]); i++) {
		if (setup_page_part(body, len, boundary, name[i], &p)) {
			FUZZ_CHECK(p.data >= body && p.len <= len && p.data + p.len <= body + len);
		}
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size};
	uint8_t how = fuzz_u8(&in);
	httpd_req_t req = {.method = (how & 1U) != 0U ? HTTP_POST : HTTP_GET,
			   .fd = (how >> 1) % 4U < 3U ? s_fd[(how >> 1) % 4U] : -1};
	const char *ip = (how >> 1) % 4U < 3U ? s_ip[(how >> 1) % 4U] : "";
	char *host, *origin, *type, *body, from[SETUP_PAGE_ADDR_MAX + 1];
	bool own;

	req.content_len = fuzz_u16(&in);
	req.piece = fuzz_u8(&in);
	req.host = host = header(&in);
	req.origin = origin = header(&in);
	req.type = type = header(&in);
	body = (char *)fuzz_copy(in.p, in.left);

	/* Its own page's request: what page_guard.h says of these headers,
	 * and never with a header longer than the room for it. An Origin
	 * header without a value is none (no browser sends that). */
	own = setup_page_is_own(&req);
	FUZZ_CHECK(own == (host != NULL && strlen(host) < 80U && page_guard_host(host, ip, NAME) &&
			   (req.method != HTTP_POST || origin == NULL || origin[0] == '\0' ||
			    (strlen(origin) < 96U && page_guard_origin(origin, host)))));
	from[SETUP_PAGE_ADDR_MAX] = 'x';
	setup_page_peer(&req, from, SETUP_PAGE_ADDR_MAX);
	FUZZ_CHECK(from[SETUP_PAGE_ADDR_MAX] == 'x' && from[0] != '\0' &&
		   strlen(from) < SETUP_PAGE_ADDR_MAX);

	form(&req, body, in.left, 64);
	form(&req, body, in.left, 400);
	parts(&req, body, in.left);
	free(host);
	free(origin);
	free(type);
	free(body);
	return 0;
}
