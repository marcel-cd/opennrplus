// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* ESP-IDF's esp_http_server.h for the robustness tests on the PC, as much
 * of it as the tested files use. A request is what the harness made of
 * its input (fuzz_page_form.c brings the functions). */

#pragma once

#include <stddef.h>
#include <sys/types.h>

#include "esp_err.h"

#define ESP_ERR_HTTPD_RESULT_TRUNC 0xb005
#define HTTP_GET                   1
#define HTTP_POST                  3

typedef void *httpd_handle_t;

typedef struct httpd_req {
	int method;
	size_t content_len;
	/* For the harness: the headers (NULL: not sent), the body, how much
	 * of it the connection still gives and in which pieces. */
	const char *host, *origin, *type;
	const char *body;
	size_t left, piece;
	int fd;
} httpd_req_t;

/* The header's length, 0: none. Its value into val; ESP_ERR_NOT_FOUND:
 * none, ESP_ERR_HTTPD_RESULT_TRUNC: longer than the room. */
size_t httpd_req_get_hdr_value_len(httpd_req_t *r, const char *field);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *field, char *val, size_t cap);
/* The next octets of the body: how many, 0 or below when the connection
 * went. */
int httpd_req_recv(httpd_req_t *r, char *buf, size_t len);
int httpd_req_to_sockfd(httpd_req_t *r);
