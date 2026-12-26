// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_ask.c
 * @brief  What a browser sees of an action that waits for the gateway's
 *         button (setup_page_wait.c): the page that says what will happen
 *         and how many presses confirm it. It asks again by itself, without a
 *         script, by its random token, until it shows the result. And the
 *         word about it on the main page, for everybody else.
 */
#include "setup_page_priv.h"

#include <string.h>

/* How often the waiting page asks. */
#define REFRESH_S 2U
/* "/wait?t=" or "/backup.txt?t=" and the token. */
#define PATH_CAP (sizeof(SETUP_PAGE_FILE_PATH "?t=") + PAGE_TOKEN_HEX)

void setup_page_token(httpd_req_t *req, char token[PAGE_TOKEN_HEX])
{
	char query[PAGE_TOKEN_HEX + 8U];

	if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
	    httpd_query_key_value(query, "t", token, PAGE_TOKEN_HEX) != ESP_OK) {
		token[0] = '\0';
	}
}

static void path_to(char out[PATH_CAP], const char *path, const char *token)
{
	strlcpy(out, path, PATH_CAP);
	strlcat(out, "?t=", PATH_CAP);
	strlcat(out, token, PATH_CAP);
}

static esp_err_t send_waiting(httpd_req_t *req, const char *token, const char *what,
			      unsigned int presses)
{
	char path[PATH_CAP];
	esp_err_t err;

	path_to(path, "/wait", token);
	err = setup_page_head(req, path, REFRESH_S);
	err = err == ESP_OK ? setup_page_printf(req, "<h2>Press the button on the gateway %u times "
						     "now</h2><p class=\"note\">%u short presses, one "
						     "after the other, within 60 seconds. Then this "
						     "happens: ", presses, presses) : err;
	err = err == ESP_OK ? setup_page_text(req, what) : err;
	err = err == ESP_OK ? setup_page_fixed(req, "</p><p>Nothing has happened yet, and nothing "
						    "will with any other number of presses. "
						    "Miscounted? Wait two seconds and start again. "
						    "Leave this page open: it shows the result by "
						    "itself.</p>") : err;
	return err == ESP_OK ? setup_page_tail(req) : err;
}

/* The browser starts the download by itself and stays on this page. */
static esp_err_t send_file_page(httpd_req_t *req, const char *token, const char *note)
{
	char path[PATH_CAP];
	esp_err_t err;

	path_to(path, SETUP_PAGE_FILE_PATH, token);
	err = setup_page_head(req, path, 0);
	err = err == ESP_OK ? setup_page_fixed(req, "<p class=\"note\">") : err;
	err = err == ESP_OK ? setup_page_text(req, note) : err;
	err = err == ESP_OK ? setup_page_fixed(req, "</p><p>Does the download not start? <a href=\"")
			    : err;
	err = err == ESP_OK ? setup_page_text(req, path) : err;
	err = err == ESP_OK ? setup_page_fixed(req, "\">Download the backup</a>: once, within a "
						    "minute. <a href=\"/\">Back</a></p>") : err;
	return err == ESP_OK ? setup_page_tail(req) : err;
}

esp_err_t setup_page_ask(httpd_req_t *req, setup_page_action_t *a)
{
	char token[PAGE_TOKEN_HEX], from[SETUP_PAGE_ADDR_MAX], what[SETUP_PAGE_WHAT_MAX];
	unsigned int presses;

	if (a == NULL) {
		return setup_page_send(req, "Not enough memory just now: try again.");
	}
	/* A copy: a browser that reads slowly outlasts the action. */
	memcpy(what, a->what, sizeof(what));
	setup_page_peer(req, from, sizeof(from));
	if (!setup_page_wait_begin(a, from, token, &presses)) {
		return setup_page_send(req, "Nothing changed: another action waits for the button. Try "
					    "again in a minute.");
	}
	return send_waiting(req, token, what, presses);
}

esp_err_t setup_page_on_wait(httpd_req_t *req)
{
	char token[PAGE_TOKEN_HEX], text[SETUP_PAGE_WHAT_MAX];
	unsigned int presses;

	setup_page_token(req, token);
	setup_page_wait_run(NULL); /* pressed, and not carried out yet */
	switch (setup_page_wait_look(token, text, sizeof(text), &presses)) {
	case PAGE_WAITING:
		return send_waiting(req, token, text, presses);
	case PAGE_FILE:
		return send_file_page(req, token, text);
	case PAGE_DONE:
		return setup_page_send(req, text);
	default:
		return setup_page_send(req, "That request is over. Without the presses it asked for "
					    "within a minute, nothing happened. This page shows how "
					    "things stand now.");
	}
}

esp_err_t setup_page_wait_banner(httpd_req_t *req)
{
	char what[SETUP_PAGE_WHAT_MAX], from[SETUP_PAGE_ADDR_MAX];
	unsigned int left_s = setup_page_wait_left_s(what, sizeof(what), from, sizeof(from));
	esp_err_t err;

	if (left_s == 0U) {
		return ESP_OK;
	}
	err = setup_page_fixed(req, "<p class=\"note\"><strong>An action waits for the gateway&rsquo;s "
				    "button.</strong> Asked for by ");
	err = err == ESP_OK ? setup_page_text(req, from) : err;
	err = err == ESP_OK ? setup_page_fixed(req, ": ") : err;
	err = err == ESP_OK ? setup_page_text(req, what) : err;
	return err == ESP_OK ? setup_page_printf(req, " Only that browser is told how many presses "
						      "confirm it. It ends in %u seconds.</p>", left_s)
			     : err;
}
