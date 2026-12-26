// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page.c
 * @brief  The setup page's server: started by the held button, stopped
 *         by its timer; its routes, each behind the same guard
 *         (setup_page_req.c); the button's short presses for an action
 *         that waits (setup_page_wait.c). The page: setup_page_html.c.
 */
#include "setup_page.h"
#include "setup_page_priv.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/discover.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "modules/join_server/join_server.h"
#include "modules/net/net.h"

static const char *TAG = "setup_page";

/* How long the page stays open after the button was held. */
#define OPEN_US     (10LL * 60LL * 1000000LL)
/* The handlers' stack: the page's texts, a log line, NVS reads, the PSA
 * crypto of a backup. */
#define SERVER_STACK 8192

/* The timer's callback only says so: the server stops on the bus task. */
TB_EVENT_NAME(SETUP, TIMEOUT);

static httpd_handle_t s_server;
static esp_timer_handle_t s_timer;

static esp_err_t on_get(httpd_req_t *req)
{
	return setup_page_send(req, NULL);
}

typedef struct {
	const char *uri;
	httpd_method_t method;
	esp_err_t (*handler)(httpd_req_t *req);
} route_t;

/* Every POST only asks (setup_page_ask()): the button lets it happen. */
static const route_t kRoutes[] = {
	{"/", HTTP_GET, on_get},
	{"/", HTTP_POST, setup_page_on_pair},
	{"/accept", HTTP_POST, setup_page_on_accept},
	{"/forget", HTTP_POST, setup_page_on_forget},
	{"/remove", HTTP_POST, setup_page_on_remove},
	{"/rekey", HTTP_POST, setup_page_on_rekey},
	{"/backup", HTTP_POST, setup_page_on_backup},
	{"/restore", HTTP_POST, setup_page_on_restore},
	{"/wait", HTTP_GET, setup_page_on_wait},
	{SETUP_PAGE_FILE_PATH, HTTP_GET, setup_page_on_file},
	{"/messages.txt", HTTP_GET, setup_page_on_messages},
};

#define ROUTES (sizeof(kRoutes) / sizeof(kRoutes[0]))

/* Every request comes through here. */
static esp_err_t guarded(httpd_req_t *req)
{
	const route_t *r = req->user_ctx;

	if (!setup_page_is_own(req)) {
		/* Nothing about the gateway: whoever sent this may read it.
		 * Then the connection goes, with whatever else it carries. */
		(void)httpd_resp_send_err(req, HTTPD_403_FORBIDDEN,
					  "Open the gateway's page by its IP address, or by its name "
					  "as its log shows it.");
		return ESP_FAIL;
	}
	/* The page is never kept, never sent on in a Referer (its URL can
	 * hold a token) and never shown inside another page. "no-referrer"
	 * would take the Origin from its own forms, too. */
	(void)httpd_resp_set_hdr(req, "Cache-Control", "no-store");
	(void)httpd_resp_set_hdr(req, "Referrer-Policy", "same-origin");
	(void)httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
	(void)httpd_resp_set_hdr(req, "Connection", "close"); /* one request each (page_conn.h) */
	return r->handler(req);
}

static void stop(void)
{
	if (s_server != NULL) {
		setup_page_conn_closing(true); /* the bus waits for this one */
		(void)httpd_stop(s_server);
		s_server = NULL;
		setup_page_wait_close();
		ESP_LOGI(TAG, "the setup page is closed");
	}
}

static esp_err_t start(void)
{
	httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
	esp_err_t err;

	cfg.stack_size = SERVER_STACK;
	cfg.max_open_sockets = SETUP_PAGE_SOCKETS;
	cfg.open_fn = setup_page_conn_open;
	cfg.close_fn = setup_page_conn_close;
	cfg.recv_wait_timeout = 3; /* s, for one read or write; for all of them: page_conn.h */
	cfg.send_wait_timeout = 3;
	cfg.max_uri_handlers = ROUTES;
	/* A browser's headers of a form with a file come near 1 KiB. */
	cfg.max_req_hdr_len = 2048;
	cfg.lru_purge_enable = true;
	setup_page_conn_closing(false);
	err = httpd_start(&s_server, &cfg);
	if (err != ESP_OK) {
		s_server = NULL;
		return err;
	}
	for (size_t i = 0; i < ROUTES; i++) {
		const httpd_uri_t uri = {
			.uri = kRoutes[i].uri,
			.method = kRoutes[i].method,
			.handler = guarded,
			.user_ctx = (void *)&kRoutes[i],
		};

		(void)httpd_register_uri_handler(s_server, &uri); /* it copies */
	}
	return ESP_OK;
}

/* The button was held: the page, for ten minutes from now. */
static void on_button_held(const TyBusEvent *e)
{
	char ip[16] = "its IP address";

	(void)e;
	setup_page_wait_button_held();
	(void)esp_timer_stop(s_timer); /* not running: an error to ignore */
	if (s_server == NULL) {
		esp_err_t err = start();

		if (err != ESP_OK) {
			ESP_LOGE(TAG, "the setup page did not start: %s", esp_err_to_name(err));
			return;
		}
	}
	(void)esp_timer_start_once(s_timer, OPEN_US);
	(void)net_ip_str(ip, sizeof(ip));
	/* The name by mDNS (.local), by the router's own DNS (plain), or the
	 * address: a PC without mDNS still gets there. */
	ESP_LOGI(TAG, "the setup page is open for ten minutes: http://%s/ — or http://%s.local/, "
	              "http://%s/", ip, discover_hostname(), discover_hostname());
}

static void on_button_short(const TyBusEvent *e)
{
	(void)e;
	setup_page_wait_button_up();
}

/* No more presses came. As many as the waiting page asked for: its action
 * runs on the server's task, also if its browser is gone meanwhile; should
 * the queue not take it, that browser's next request carries it out. One
 * alone: a node may join, as without the page. */
static void on_presses(const TyBusEvent *e)
{
	page_count_t what = setup_page_wait_count();

	(void)e;
	if (what == PAGE_COUNT_CONFIRMED && s_server != NULL) {
		(void)httpd_queue_work(s_server, setup_page_wait_run, NULL);
	} else if (what == PAGE_COUNT_JOIN) {
		join_server_open(0);
	}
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
	{ NULL, BUTTON_EVENT_HELD,   NULL, on_button_held,  NULL, NULL, false },
	{ NULL, BUTTON_EVENT_SHORT,  NULL, on_button_short, NULL, NULL, false },
	{ NULL, SETUP_EVENT_PRESSES, NULL, on_presses,      NULL, NULL, false },
	{ NULL, SETUP_EVENT_TIMEOUT, NULL, on_timeout,      NULL, NULL, false },
};

static TyBusSubscriber s_sub =
	TB_SUBSCRIBER("setup_page", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t setup_page_init(void)
{
	const esp_timer_create_args_t args = {.callback = &timer_cb, .name = "setup_page"};
	esp_err_t err = esp_timer_create(&args, &s_timer);

	err = err == ESP_OK ? setup_page_wait_init() : err;
	if (err == ESP_OK) {
		tyBusSubscribe(&s_sub);
	}
	return err;
}
