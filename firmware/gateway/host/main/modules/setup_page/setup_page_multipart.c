// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_multipart.c
 * @brief  A form with a file (multipart/form-data, RFC 7578): its
 *         boundary, and a part by its name. Enough for the restore form —
 *         a passphrase and a file — not a general parser.
 */
#include "setup_page_priv.h"

#include <stdio.h>
#include <string.h>

/* The first `what` in [p, p + len), NULL none. */
static const char *find(const char *p, size_t len, const char *what, size_t what_len)
{
	for (size_t i = 0; what_len <= len && i <= len - what_len; i++) {
		if (memcmp(&p[i], what, what_len) == 0) {
			return &p[i];
		}
	}
	return NULL;
}

bool setup_page_boundary(httpd_req_t *req, char *out, size_t cap)
{
	char type[160];
	const char *b;
	size_t n;

	if (httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type)) != ESP_OK ||
	    strncmp(type, "multipart/form-data", 19) != 0 ||
	    (b = strstr(type, "boundary=")) == NULL) {
		return false;
	}
	b += 9;
	if (*b == '"') {
		b++;
	}
	n = strcspn(b, "\";");
	if (n == 0U || n + 3U > cap) {
		return false;
	}
	out[0] = '-'; /* the delimiter: "--" and the boundary */
	out[1] = '-';
	memcpy(&out[2], b, n);
	out[n + 2U] = '\0';
	return true;
}

bool setup_page_part(const char *body, size_t len, const char *boundary, const char *name,
		     setup_page_part_t *out)
{
	size_t dlen = strlen(boundary);
	char want[48];
	/* "; name=" — not the end of "; filename=" */
	size_t wlen = (size_t)snprintf(want, sizeof(want), "; name=\"%s\"", name);
	const char *p = find(body, len, boundary, dlen);

	while (p != NULL) {
		const char *end = body + len;
		const char *head = p + dlen;
		const char *data = find(head, (size_t)(end - head), "\r\n\r\n", 4);
		const char *next;

		if (data == NULL) {
			return false;
		}
		data += 4;
		next = find(data, (size_t)(end - data), boundary, dlen);
		if (next == NULL || next - data < 2) {
			return false;
		}
		if (find(head, (size_t)(data - head), want, wlen) != NULL) {
			out->data = data;
			out->len = (size_t)(next - data) - 2U; /* the CRLF before the delimiter */
			return true;
		}
		p = next;
	}
	return false;
}
