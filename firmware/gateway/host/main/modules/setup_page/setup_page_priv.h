// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* setup_page internals shared by its files (not an API). */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bus/events.h"
#include "cloud/cloud_url.h"
#include "esp_err.h"
#include "esp_http_server.h"
#include "modules/backup/backup_crypt.h"
#include "page_confirm.h"

#define SETUP_PAGE_NOTE_MAX 256 /* a note, a sentence or two */
#define SETUP_PAGE_WHAT_MAX 320 /* one with a cloud's address in it */
#define SETUP_PAGE_ADDR_MAX 48  /* an IP address as text */

/* ---- setup_page_conn.c: the connections ------------------------------- */

#define SETUP_PAGE_SOCKETS 3 /* open at a time */

/* The server's open_fn and close_fn. closing: every connection ends at
 * its next read or write, so that httpd_stop() does not wait for a slow
 * one (any task). */
esp_err_t setup_page_conn_open(httpd_handle_t hd, int fd);
void setup_page_conn_close(httpd_handle_t hd, int fd);
void setup_page_conn_closing(bool closing);

/* ---- setup_page_req.c: a request -------------------------------------- */

/* The request was made to this gateway's own address or name and, a
 * form, comes from its own page (page_guard.h). Everything else gets
 * nothing. */
bool setup_page_is_own(httpd_req_t *req);

/* The request's body, URL-encoded, into buf (NUL-terminated): false if it
 * is longer than cap - 1 or the connection went; "%41+b" -> "A b" in
 * place. The address of the browser that sent the request. */
bool setup_page_body(httpd_req_t *req, char *buf, size_t cap);
void setup_page_form_decode(char *s);
void setup_page_peer(httpd_req_t *req, char *out, size_t cap);

/* ---- setup_page_wait.c: what a form asks for waits for the button ---- */

/* What a form asks for, on the heap: wiped and freed by setup_page_wait.c
 * once it was carried out or its time is over. */
typedef struct setup_page_action {
	/* Carries it out, on the server's task; the result as a note. A file
	 * left in `file` is offered for download, once. */
	void (*run)(struct setup_page_action *a, char *note, size_t cap);
	const char *name; /* for the log: nothing that was typed */
	char what[SETUP_PAGE_WHAT_MAX]; /* what will happen, for the page */
	char address[CLOUD_URL_MAX];
	char secret[BACKUP_PASS_MAX + 1U]; /* a pairing code, a passphrase */
	uint8_t eui64[8];
	char *file; /* malloc'd: a backup, to restore or to download */
	size_t file_len;
} setup_page_action_t;

/* A new one, empty but for these two; NULL: no memory. */
setup_page_action_t *setup_page_action_new(void (*run)(setup_page_action_t *, char *, size_t),
					   const char *name);
/* Wiped and freed; NULL: nothing. */
void setup_page_action_free(setup_page_action_t *a);

/* An action waits from now on, asked for by the browser at `from`; its
 * token, and how many presses confirm it: for that browser alone. false:
 * another one is not finished, and this one is dropped. */
bool setup_page_wait_begin(setup_page_action_t *a, const char *from, char token[PAGE_TOKEN_HEX],
			   unsigned int *presses);
/* What became of the action with this token, and the text for it: what
 * will happen, or its result ("" for PAGE_NONE). While it waits, how many
 * presses confirm it. */
page_state_t setup_page_wait_look(const char *token, char *text, size_t cap,
				  unsigned int *presses);
/* The file of this token, once; the caller wipes and frees it. NULL:
 * none, or not with this token. */
char *setup_page_wait_file(const char *token, size_t *len);
/* The seconds an action still waits for the button (0: none does), what
 * it is and who asked. */
unsigned int setup_page_wait_left_s(char *what, size_t cap, char *from, size_t from_cap);

esp_err_t setup_page_wait_init(void);
/* The button was let go after a short press. PAGE_GAP_US after the last
 * one: SETUP_EVENT_PRESSES, and what they meant — confirmed:
 * setup_page_wait_run() is due on the server's task. */
TB_EVENT_GLOBAL(SETUP, PRESSES);
void setup_page_wait_button_up(void);
page_count_t setup_page_wait_count(void);
void setup_page_wait_button_held(void);
void setup_page_wait_run(void *unused);
/* The page closes, its server has stopped: what waits is wiped. */
void setup_page_wait_close(void);

/* ---- setup_page_ask.c: the pages about it ----------------------------- */

/* The checked form's answer: the page that says what will happen and asks
 * for the button. Takes the action over (NULL: says there is no memory);
 * while another one waits, that is said and this one is dropped. */
esp_err_t setup_page_ask(httpd_req_t *req, setup_page_action_t *a);
/* GET /wait?t=<token>: that page again, then the result. */
esp_err_t setup_page_on_wait(httpd_req_t *req);
/* The request's token (?t=…); "": none. */
void setup_page_token(httpd_req_t *req, char token[PAGE_TOKEN_HEX]);
/* On the main page: somebody's action waits for the button. */
esp_err_t setup_page_wait_banner(httpd_req_t *req);

/* ---- setup_page_html.c ------------------------------------------------ */

/* The page as the answer to a request. `note`: a sentence about the form
 * just sent, NULL none. */
esp_err_t setup_page_send(httpd_req_t *req, const char *note);
/* The start of a page and its end, with the end of the answer. refresh:
 * the path the browser asks for by itself after that many seconds, NULL
 * none. */
esp_err_t setup_page_head(httpd_req_t *req, const char *refresh, unsigned int after_s);
esp_err_t setup_page_tail(httpd_req_t *req);
/* Pieces of it: fixed HTML; text with the characters that mean something
 * in HTML as entities; numbers and hex through a format (no text). */
esp_err_t setup_page_fixed(httpd_req_t *req, const char *part);
esp_err_t setup_page_text(httpd_req_t *req, const char *text);
esp_err_t setup_page_printf(httpd_req_t *req, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));

/* ---- the page's parts and their forms --------------------------------- */

/* setup_page_cloud.c: a cloud that waits to be accepted (nothing without
 * one), the cloud's part; POST / (a pairing code), POST /accept, POST
 * /forget. */
esp_err_t setup_page_offer_send(httpd_req_t *req);
esp_err_t setup_page_cloud_send(httpd_req_t *req);
esp_err_t setup_page_on_pair(httpd_req_t *req);
esp_err_t setup_page_on_accept(httpd_req_t *req);
esp_err_t setup_page_on_forget(httpd_req_t *req);

/* setup_page_net.c: the network, its nodes, the backup, and their forms. */
esp_err_t setup_page_net_send(httpd_req_t *req);

/* setup_page_actions.c: POST /remove, POST /rekey, GET /messages.txt. */
esp_err_t setup_page_on_remove(httpd_req_t *req);
esp_err_t setup_page_on_rekey(httpd_req_t *req);
esp_err_t setup_page_on_messages(httpd_req_t *req);

/* setup_page_backup.c: POST /backup, GET /backup.txt?t=<token> (the file
 * it made, once), POST /restore (multipart). */
#define SETUP_PAGE_FILE_PATH "/backup.txt"
esp_err_t setup_page_on_backup(httpd_req_t *req);
esp_err_t setup_page_on_file(httpd_req_t *req);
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
