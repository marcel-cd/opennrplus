// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_req.c
 * @brief  What every request to the setup page goes through first — was
 *         it meant for this gateway, does its form come from this page
 *         (page_guard.h) — and what the forms' handlers read of it: the
 *         body, the sender's address.
 */
#include "setup_page_priv.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "lwip/sockets.h"
#include "modules/net/net.h"
#include "page_guard.h"

static const char *TAG = "setup_page";

/* An address as a URL has it; "" if it is none. A server that listens on
 * IPv6 too sees an IPv4 browser as ::ffff:a.b.c.d. */
static void address_text(const struct sockaddr_storage *ss, char *out, size_t cap)
{
	out[0] = '\0';
	if (ss->ss_family == AF_INET) {
		(void)inet_ntop(AF_INET, &((const struct sockaddr_in *)ss)->sin_addr, out,
				(socklen_t)cap);
	}
#if CONFIG_LWIP_IPV6
	if (ss->ss_family == AF_INET6) {
		const struct in6_addr *a = &((const struct sockaddr_in6 *)ss)->sin6_addr;
		static const uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};

		if (memcmp(a, mapped, sizeof(mapped)) == 0) {
			(void)inet_ntop(AF_INET, (const uint8_t *)a + sizeof(mapped), out,
					(socklen_t)cap);
		} else if (inet_ntop(AF_INET6, a, &out[1], (socklen_t)(cap - 2U)) != NULL) {
			out[0] = '[';
			strlcat(out, "]", cap);
		} else {
			out[0] = '\0';
		}
	}
#endif
}

void setup_page_peer(httpd_req_t *req, char *out, size_t cap)
{
	struct sockaddr_storage ss;
	socklen_t len = sizeof(ss);

	out[0] = '\0';
	if (getpeername(httpd_req_to_sockfd(req), (struct sockaddr *)&ss, &len) == 0) {
		address_text(&ss, out, cap);
	}
	if (out[0] == '\0') {
		strlcpy(out, "an unknown address", cap);
	}
}

/* A header's value into out; NULL: the request has none. One too long
 * for out is a text that matches nothing. */
static const char *header(httpd_req_t *req, const char *name, char *out, size_t cap)
{
	if (httpd_req_get_hdr_value_len(req, name) == 0U) {
		return NULL;
	}
	if (httpd_req_get_hdr_value_str(req, name, out, cap) != ESP_OK) {
		out[0] = '\0';
	}
	return out;
}

bool setup_page_is_own(httpd_req_t *req)
{
	struct sockaddr_storage ss;
	socklen_t len = sizeof(ss);
	char host[80], origin[96], ip[SETUP_PAGE_ADDR_MAX] = "", from[SETUP_PAGE_ADDR_MAX];

	/* The address this request came to: the gateway's own on that
	 * interface, whatever it is by now. */
	if (getsockname(httpd_req_to_sockfd(req), (struct sockaddr *)&ss, &len) == 0) {
		address_text(&ss, ip, sizeof(ip));
	}
	const char *h = header(req, "Host", host, sizeof(host));
	bool own = page_guard_host(h, ip, net_hostname()) &&
		   (req->method != HTTP_POST ||
		    page_guard_origin(header(req, "Origin", origin, sizeof(origin)), h));

	if (!own) {
		setup_page_peer(req, from, sizeof(from));
		ESP_LOGW(TAG, "a request from %s refused: it was not meant for this gateway's page",
			 from);
	}
	return own;
}

bool setup_page_body(httpd_req_t *req, char *buf, size_t cap)
{
	size_t got = 0;

	if (req->content_len >= cap) {
		return false;
	}
	while (got < req->content_len) {
		int n = httpd_req_recv(req, &buf[got], req->content_len - got);

		if (n <= 0) {
			return false; /* the connection is gone */
		}
		got += (size_t)n;
	}
	buf[got] = '\0';
	return true;
}

void setup_page_form_decode(char *s)
{
	char *out = s;

	for (; *s != '\0'; s++) {
		if (*s == '+') {
			*out++ = ' ';
		} else if (*s == '%' && s[1] != '\0' && s[2] != '\0') {
			const char hex[3] = {s[1], s[2], '\0'};

			*out++ = (char)strtoul(hex, NULL, 16);
			s += 2;
		} else {
			*out++ = *s;
		}
	}
	*out = '\0';
}
