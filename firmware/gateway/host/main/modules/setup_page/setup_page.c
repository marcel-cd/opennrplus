// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page.c
 * @brief  The setup page's server: started by the held button, stopped
 *         by its timer; its routes, the cloud's forms it takes
 *         (setup_page.h), and what every form needs: the Origin guard,
 *         the body. The network's forms: setup_page_actions.c,
 *         setup_page_backup.c.
 */
#include "setup_page.h"
#include "setup_page_priv.h"

#include <stdlib.h>
#include <string.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/cloud_url.h"
#include "cloud/discover.h"
#include "cloud/hello.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "modules/net/net.h"

static const char *TAG = "setup_page";

/* How long the page stays open after the button was held. */
#define OPEN_US     (10LL * 60LL * 1000000LL)
/* The form's body, URL-encoded: an address and a code, with room. */
#define FORM_MAX    512
/* The handlers' stack: the page's texts, a log line, NVS reads, the PSA
 * crypto of a backup. */
#define SERVER_STACK 8192

/* The timer's callback only says so: the server stops on the bus task. */
TB_EVENT_NAME(SETUP, TIMEOUT);

static httpd_handle_t s_server;
static esp_timer_handle_t s_timer;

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

static esp_err_t on_get(httpd_req_t *req)
{
	return setup_page_send(req, NULL);
}

/* A form on another site's page is not this page's: a browser names the
 * sending page in Origin, and that must be the address this page was
 * asked at. (No Origin: no browser's cross-site form.) */
bool setup_page_own_form(httpd_req_t *req)
{
	char origin[96];
	char host[80];

	if (httpd_req_get_hdr_value_len(req, "Origin") == 0U) {
		return true;
	}
	if (httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin)) != ESP_OK ||
	    httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) {
		return false;
	}
	const char *from = strstr(origin, "://");

	return from != NULL && strcmp(from + 3, host) == 0;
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

/* "Disconnect from this cloud": a person lets the gateway go — its
 * certificate, its name and the cloud it belonged to are forgotten (its
 * own network stays, a followed one goes: net_config_role.c), and it
 * says hello again. */
static esp_err_t on_forget(httpd_req_t *req)
{
	if (!setup_page_own_form(req)) {
		return setup_page_send(req, SETUP_PAGE_NOT_OWN);
	}
	hello_forget();
	return setup_page_send(req, "This gateway is disconnected from its cloud.");
}

/* The form: an address and a pairing code for the hello task. Neither
 * goes to the log. */
static esp_err_t on_post(httpd_req_t *req)
{
	char body[FORM_MAX];
	char address[CLOUD_URL_MAX];
	char code[40];
	const char *note = "That is not a cloud address and a pairing code this gateway can use.";

	if (!setup_page_own_form(req)) {
		return setup_page_send(req, SETUP_PAGE_NOT_OWN);
	}
	if (!setup_page_body(req, body, sizeof(body))) {
		return setup_page_send(req, note);
	}
	if (httpd_query_key_value(body, "address", address, sizeof(address)) == ESP_OK &&
	    httpd_query_key_value(body, "code", code, sizeof(code)) == ESP_OK) {
		setup_page_form_decode(address);
		setup_page_form_decode(code);

		esp_err_t err = hello_pair(address, code);

		note = err == ESP_OK ? NULL
		     : err == ESP_ERR_INVALID_STATE ? "This gateway is added to a cloud already."
		     : note;
	}
	memset(body, 0, sizeof(body));
	memset(code, 0, sizeof(code));
	return setup_page_send(req, note);
}

static void stop(void)
{
	if (s_server != NULL) {
		(void)httpd_stop(s_server);
		s_server = NULL;
		ESP_LOGI(TAG, "the setup page is closed");
	}
}

/* The button was held: the page, for ten minutes from now. */
static void on_button_held(const TyBusEvent *e)
{
	static const httpd_uri_t routes[] = {
		{.uri = "/", .method = HTTP_GET, .handler = on_get},
		{.uri = "/", .method = HTTP_POST, .handler = on_post},
		{.uri = "/forget", .method = HTTP_POST, .handler = on_forget},
		{.uri = "/remove", .method = HTTP_POST, .handler = setup_page_on_remove},
		{.uri = "/rekey", .method = HTTP_POST, .handler = setup_page_on_rekey},
		{.uri = "/backup", .method = HTTP_POST, .handler = setup_page_on_backup},
		{.uri = "/restore", .method = HTTP_POST, .handler = setup_page_on_restore},
		{.uri = "/messages.txt", .method = HTTP_GET, .handler = setup_page_on_messages},
	};
	httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();

	(void)e;
	(void)esp_timer_stop(s_timer); /* not running: an error to ignore */
	if (s_server == NULL) {
		cfg.stack_size = SERVER_STACK;
		cfg.max_open_sockets = 3;
		cfg.max_uri_handlers = sizeof(routes) / sizeof(routes[0]);
		/* A browser's headers of a form with a file come near 1 KiB. */
		cfg.max_req_hdr_len = 2048;
		cfg.lru_purge_enable = true;

		esp_err_t err = httpd_start(&s_server, &cfg);

		if (err != ESP_OK) {
			s_server = NULL;
			ESP_LOGE(TAG, "the setup page did not start: %s", esp_err_to_name(err));
			return;
		}
		for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
			(void)httpd_register_uri_handler(s_server, &routes[i]);
		}
	}
	(void)esp_timer_start_once(s_timer, OPEN_US);
	char ip[16] = "its IP address";

	(void)net_ip_str(ip, sizeof(ip));
	/* The name by mDNS (.local), by the router's own DNS (plain), or the
	 * address: a PC without mDNS still gets there. */
	ESP_LOGI(TAG, "the setup page is open for ten minutes: http://%s/ — or http://%s.local/, "
	              "http://%s/", ip, discover_hostname(), discover_hostname());
}

static void on_timeout(const TyBusEvent *e)
{
	(void)e;
	if (!esp_timer_is_active(s_timer)) { /* not held again meanwhile */
		stop();
	}
}

static void timer_cb(void *arg)
{
	(void)arg;
	tyBusPublish(SETUP_EVENT_TIMEOUT, NULL, 0);
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, BUTTON_EVENT_HELD,   NULL, on_button_held, NULL, NULL, false },
	{ NULL, SETUP_EVENT_TIMEOUT, NULL, on_timeout,     NULL, NULL, false },
};

static TyBusSubscriber s_sub =
	TB_SUBSCRIBER("setup_page", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t setup_page_init(void)
{
	const esp_timer_create_args_t args = {.callback = &timer_cb, .name = "setup_page"};
	esp_err_t err = esp_timer_create(&args, &s_timer);

	if (err == ESP_OK) {
		tyBusSubscribe(&s_sub);
	}
	return err;
}
