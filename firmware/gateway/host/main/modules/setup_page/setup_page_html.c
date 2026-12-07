// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_html.c
 * @brief  The setup page's HTML: self-contained, no script, sent in
 *         pieces — the fixed parts straight from flash, the few live
 *         ones through a small buffer.
 */
#include "setup_page_priv.h"

#include <ctype.h>
#include <string.h>

#include "cloud/hello.h"
#include "cloud/identity.h"
#include "keystore/keystore.h"

static const char HEAD[] =
	"<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
	"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
	"<title>OpenNR+ gateway</title><style>"
	"body{margin:0;background:#f3f4f6;color:#1b2430;"
	"font:16px/1.5 system-ui,-apple-system,Segoe UI,sans-serif}"
	"main{max-width:30rem;margin:2rem auto;padding:1.5rem 1.75rem;background:#fff;"
	"border:1px solid #d8dce3;border-radius:8px}"
	"h1{font-size:1.3rem;margin:0 0 .5rem}"
	"h2{font-size:1rem;margin:1.75rem 0 0;padding-top:1.25rem;border-top:1px solid #e3e6eb}"
	"dt{margin-top:1rem;font-size:.75rem;letter-spacing:.06em;text-transform:uppercase;"
	"color:#5c6878}"
	"dd{margin:.15rem 0 0}"
	"code{font:1.15rem ui-monospace,Menlo,Consolas,monospace;letter-spacing:.04em}"
	"label{display:block;margin-top:1rem;font-size:.9rem}"
	"input{display:block;box-sizing:border-box;width:100%;margin-top:.25rem;padding:.5rem;"
	"font:inherit;border:1px solid #b4bcc8;border-radius:4px}"
	"button{margin-top:1.25rem;padding:.55rem 1.4rem;font:inherit;color:#fff;"
	"background:#1f5fbf;border:0;border-radius:4px}"
	"p{font-size:.85rem;color:#5c6878}"
	".warn{background:#b3261e}"
	".note{padding:.6rem .8rem;background:#fff3d1;border-radius:4px;color:#1b2430}"
	"</style></head><body><main><h1>OpenNR+ gateway</h1>"
	"<dl><dt>Fingerprint</dt><dd><code>";

static const char STATUS[] = "</code></dd><dt>Status</dt><dd>";

static const char STATUS_END[] =
	".</dd></dl><p>The cloud shows this fingerprint when it lists the gateway: "
	"compare the two before you add it there. <a href=\"/\">Refresh</a> to see "
	"the current status.</p>";

static const char FORM[] =
	"<h2>Connect to a cloud</h2>"
	"<p>For a cloud that is not in this network: its address and the pairing "
	"code of its &ldquo;Add a gateway&rdquo;.</p>"
	"<form method=\"post\" action=\"/\">"
	"<label>Cloud address<input name=\"address\" required maxlength=\"120\" "
	"placeholder=\"cloud.example\" autocapitalize=\"none\" autocorrect=\"off\" "
	"spellcheck=\"false\"></label>"
	"<label>Pairing code<input name=\"code\" required maxlength=\"32\" "
	"placeholder=\"K7QP-M2XD\" autocomplete=\"off\" autocapitalize=\"characters\" "
	"spellcheck=\"false\"></label>"
	"<button type=\"submit\">Connect</button></form>";

static const char FORGET[] =
	"<h2>Disconnect from this cloud</h2>"
	"<p>The gateway forgets its cloud: its certificate and its name there, "
	"and the radio network it got from it &mdash; that network stops, and its "
	"nodes are no longer known here. Any cloud can then add the gateway. "
	"Remove it in its cloud first: a cloud that still lists it takes it "
	"back at once.</p>"
	"<form method=\"post\" action=\"/forget\">"
	"<button type=\"submit\" class=\"warn\">Disconnect</button></form>";

static const char TAIL[] =
	"<p>This page closes by itself ten minutes after the gateway's button was "
	"held.</p></main></body></html>";

/* Text into the page: the few characters that mean something in HTML
 * as entities. */
static esp_err_t send_text(httpd_req_t *req, const char *text)
{
	char buf[96];
	size_t n = 0;
	esp_err_t err = ESP_OK;

	for (; *text != '\0' && err == ESP_OK; text++) {
		const char *ent = *text == '&' ? "&amp;" : *text == '<' ? "&lt;"
				: *text == '>' ? "&gt;" : *text == '"' ? "&quot;" : NULL;

		if (ent != NULL) {
			memcpy(&buf[n], ent, strlen(ent));
			n += strlen(ent);
		} else {
			buf[n++] = *text;
		}
		if (n + 6U > sizeof(buf)) { /* no room for the longest entity */
			err = httpd_resp_send_chunk(req, buf, (ssize_t)n);
			n = 0;
		}
	}
	if (err == ESP_OK && n > 0U) {
		err = httpd_resp_send_chunk(req, buf, (ssize_t)n);
	}
	return err;
}

static esp_err_t send_fixed(httpd_req_t *req, const char *part)
{
	return httpd_resp_send_chunk(req, part, HTTPD_RESP_USE_STRLEN);
}

esp_err_t setup_page_send(httpd_req_t *req, const char *note)
{
	char text[HELLO_TEXT_MAX];
	esp_err_t err = httpd_resp_set_type(req, "text/html; charset=utf-8");

	hello_state_text(text, sizeof(text));
	text[0] = (char)toupper((unsigned char)text[0]); /* a sentence on the page */
	err = err == ESP_OK ? httpd_resp_set_hdr(req, "Cache-Control", "no-store") : err;
	err = err == ESP_OK ? send_fixed(req, HEAD) : err;
	err = err == ESP_OK ? send_text(req, keystore_fingerprint()) : err;
	err = err == ESP_OK ? send_fixed(req, STATUS) : err;
	err = err == ESP_OK ? send_text(req, text) : err;
	err = err == ESP_OK ? send_fixed(req, STATUS_END) : err;
	if (note != NULL) {
		err = err == ESP_OK ? send_fixed(req, "<p class=\"note\">") : err;
		err = err == ESP_OK ? send_text(req, note) : err;
		err = err == ESP_OK ? send_fixed(req, "</p>") : err;
	}
	/* A cloud's address and code while the gateway has no certificate;
	 * the way out of its cloud while it belongs to one — with a
	 * certificate, or still pinned to a cloud that no longer lists it
	 * (then both). */
	bool added = identity_is_enrolled();

	if (!added) {
		err = err == ESP_OK ? send_fixed(req, FORM) : err;
	}
	if (added || identity_has_pin()) {
		err = err == ESP_OK ? send_fixed(req, FORGET) : err;
	}
	err = err == ESP_OK ? send_fixed(req, TAIL) : err;
	return err == ESP_OK ? httpd_resp_send_chunk(req, NULL, 0) : err;
}
