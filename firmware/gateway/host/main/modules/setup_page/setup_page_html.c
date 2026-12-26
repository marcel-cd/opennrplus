// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_html.c
 * @brief  The setup page's HTML: self-contained, no script, sent in
 *         pieces — the fixed parts straight from flash, the few live
 *         ones through a small buffer. The frame, the fingerprint and the
 *         status here; the cloud: setup_page_cloud.c; the network, its
 *         nodes and the backup: setup_page_net.c.
 */
#include "setup_page_priv.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "cloud/hello.h"
#include "keystore/keystore.h"

static const char HEAD[] =
	"<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">";

static const char STYLE[] =
	"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
	"<title>OpenNR+ gateway</title><style>"
	"body{margin:0;background:#f3f4f6;color:#1b2430;"
	"font:16px/1.5 system-ui,-apple-system,Segoe UI,sans-serif}"
	"main{max-width:46rem;margin:2rem auto;padding:1.5rem 1.75rem;background:#fff;"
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
	".t{overflow-x:auto}"
	"table{border-collapse:collapse;font-size:.85rem;margin-top:.75rem;width:100%}"
	"th,td{text-align:left;padding:.3rem .5rem;border-bottom:1px solid #e3e6eb;"
	"white-space:nowrap}"
	"th{font-weight:600;color:#5c6878}"
	"td code{font-size:.85rem}"
	"td form,td button{margin:0}"
	"td button{padding:.25rem .7rem}"
	".warn{background:#b3261e}"
	".note{padding:.6rem .8rem;background:#fff3d1;border-radius:4px;color:#1b2430}"
	"</style></head><body><main><h1>OpenNR+ gateway</h1>";

static const char FINGERPRINT[] = "<dl><dt>Fingerprint</dt><dd><code>";

static const char STATUS[] = "</code></dd><dt>Status</dt><dd>";

static const char STATUS_END[] =
	".</dd></dl><p>The cloud shows this fingerprint when it lists the gateway: "
	"compare the two before you add it there. <a href=\"/\">Refresh</a> to see "
	"the current status.</p>";

static const char TAIL[] =
	"<p>Everything you ask for here waits for the gateway's button: the next page "
	"says how many short presses confirm it. The page has no password and is not encrypted: while it is open, "
	"anybody in this network can read it. It closes by itself ten minutes after "
	"the button was held.</p></main></body></html>";

/* Text into the page: the few characters that mean something in HTML
 * as entities. */
esp_err_t setup_page_text(httpd_req_t *req, const char *text)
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

esp_err_t setup_page_fixed(httpd_req_t *req, const char *part)
{
	return httpd_resp_send_chunk(req, part, HTTPD_RESP_USE_STRLEN);
}

esp_err_t setup_page_printf(httpd_req_t *req, const char *fmt, ...)
{
	char buf[160];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (n < 0) {
		return ESP_FAIL;
	}
	return httpd_resp_send_chunk(req, buf, n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1);
}

esp_err_t setup_page_head(httpd_req_t *req, const char *refresh, unsigned int after_s)
{
	esp_err_t err = httpd_resp_set_type(req, "text/html; charset=utf-8");

	err = err == ESP_OK ? setup_page_fixed(req, HEAD) : err;
	if (refresh != NULL) {
		err = err == ESP_OK ? setup_page_printf(req, "<meta http-equiv=\"refresh\" "
							     "content=\"%u;url=", after_s) : err;
		err = err == ESP_OK ? setup_page_text(req, refresh) : err;
		err = err == ESP_OK ? setup_page_fixed(req, "\">") : err;
	}
	return err == ESP_OK ? setup_page_fixed(req, STYLE) : err;
}

esp_err_t setup_page_tail(httpd_req_t *req)
{
	esp_err_t err = setup_page_fixed(req, TAIL);

	return err == ESP_OK ? httpd_resp_send_chunk(req, NULL, 0) : err;
}

esp_err_t setup_page_send(httpd_req_t *req, const char *note)
{
	char text[HELLO_TEXT_MAX];
	esp_err_t err = setup_page_head(req, NULL, 0);

	hello_state_text(text, sizeof(text));
	text[0] = (char)toupper((unsigned char)text[0]); /* a sentence on the page */
	err = err == ESP_OK ? setup_page_fixed(req, FINGERPRINT) : err;
	err = err == ESP_OK ? setup_page_text(req, keystore_fingerprint()) : err;
	err = err == ESP_OK ? setup_page_fixed(req, STATUS) : err;
	err = err == ESP_OK ? setup_page_text(req, text) : err;
	err = err == ESP_OK ? setup_page_fixed(req, STATUS_END) : err;
	if (note != NULL) {
		err = err == ESP_OK ? setup_page_fixed(req, "<p class=\"note\">") : err;
		err = err == ESP_OK ? setup_page_text(req, note) : err;
		err = err == ESP_OK ? setup_page_fixed(req, "</p>") : err;
	}
	err = err == ESP_OK ? setup_page_wait_banner(req) : err;
	err = err == ESP_OK ? setup_page_offer_send(req) : err;
	err = err == ESP_OK ? setup_page_net_send(req) : err;
	err = err == ESP_OK ? setup_page_cloud_send(req) : err;
	return err == ESP_OK ? setup_page_tail(req) : err;
}
