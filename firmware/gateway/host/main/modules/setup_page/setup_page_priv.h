// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* setup_page internals shared by its files (not an API). */

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"
#include "esp_http_server.h"

#define SETUP_PAGE_NOT_OWN "That was not sent from this page: nothing changed."
#define SETUP_PAGE_NOTE_MAX 192 /* a note made with numbers in it */

/* setup_page.c: a form of this page — not one on another site's page
 * (Origin); the request's body, URL-encoded, into buf (NUL-terminated):
 * false if it is longer than cap - 1 or the connection went; "%41+b" ->
 * "A b" in place. */
bool setup_page_own_form(httpd_req_t *req);
bool setup_page_body(httpd_req_t *req, char *buf, size_t cap);
void setup_page_form_decode(char *s);

/* setup_page_html.c: the page as the answer to a request. `note`: a
 * sentence about the form just sent, NULL none. */
esp_err_t setup_page_send(httpd_req_t *req, const char *note);
/* Pieces of it: fixed HTML; text with the characters that mean something
 * in HTML as entities; numbers and hex through a format (no text). */
esp_err_t setup_page_fixed(httpd_req_t *req, const char *part);
esp_err_t setup_page_text(httpd_req_t *req, const char *text);
esp_err_t setup_page_printf(httpd_req_t *req, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));

/* setup_page_net.c: the network, its nodes, the backup, and their forms. */
esp_err_t setup_page_net_send(httpd_req_t *req);

/* setup_page_actions.c: POST /remove, POST /rekey, GET /messages.txt. */
esp_err_t setup_page_on_remove(httpd_req_t *req);
esp_err_t setup_page_on_rekey(httpd_req_t *req);
esp_err_t setup_page_on_messages(httpd_req_t *req);

/* setup_page_backup.c: POST /backup (the file), POST /restore (multipart). */
esp_err_t setup_page_on_backup(httpd_req_t *req);
esp_err_t setup_page_on_restore(httpd_req_t *req);

/* setup_page_multipart.c: the boundary of a multipart/form-data request
 * (its Content-Type) into out; false: none. The part named `name` of
 * body: its data, false if there is none. */
typedef struct {
	const char *data;
	size_t len;
} setup_page_part_t;

bool setup_page_boundary(httpd_req_t *req, char *out, size_t cap);
bool setup_page_part(const char *body, size_t len, const char *boundary, const char *name,
		     setup_page_part_t *out);
