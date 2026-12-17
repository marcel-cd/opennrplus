// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_actions.c
 * @brief  The setup page's network forms (doc/gateway/network-owner.org):
 *         remove a node (its keys change after, K2), change the keys, and
 *         the app messages as a text file — one line each: time, EUI-64,
 *         length, the octets kept in hex. A POST from another site's page
 *         changes nothing (Origin).
 */
#include "setup_page_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"

#include "modules/app_msgs/app_msgs.h"
#include "modules/join_server/join_server.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "setup_page";

static bool parse_eui64(const char *s, uint8_t out[8])
{
	if (strlen(s) != 16U) {
		return false;
	}
	for (int i = 0; i < 8; i++) {
		char byte[3] = {s[2 * i], s[2 * i + 1], '\0'};
		char *end;

		out[i] = (uint8_t)strtoul(byte, &end, 16);
		if (*end != '\0') {
			return false;
		}
	}
	return true;
}

/* The note after a key change was asked for. */
static const char *rekey_note(esp_err_t err)
{
	return err == ESP_OK ? "The network's keys change: the next keys go to every node now."
	       : err == ESP_ERR_NOT_FINISHED
		       ? "The key change waits: a follower is away. It starts when every one is "
			 "reached again."
	       : err == ESP_ERR_INVALID_STATE
		       ? "This gateway follows another gateway's network: that one changes the keys."
		       : "The keys could not change just now.";
}

esp_err_t setup_page_on_remove(httpd_req_t *req)
{
	char body[64], eui[20], note[SETUP_PAGE_NOTE_MAX];
	net_config_rekey_t r;
	uint8_t e[8];

	if (!setup_page_own_form(req)) {
		return setup_page_send(req, SETUP_PAGE_NOT_OWN);
	}
	if (!setup_page_body(req, body, sizeof(body)) ||
	    httpd_query_key_value(body, "eui64", eui, sizeof(eui)) != ESP_OK ||
	    !parse_eui64(eui, e)) {
		return setup_page_send(req, "That is not a node of this gateway.");
	}
	esp_err_t err = join_server_remove(e);

	if (err != ESP_OK) {
		return setup_page_send(req, err == ESP_ERR_NOT_FOUND ? "That node is not registered "
								       "(any more)."
								     : "The node could not be removed.");
	}
	ESP_LOGI(TAG, "%s removed on the page", eui);
	net_config_rekey_get(&r);
	snprintf(note, sizeof(note), "%s is removed. %s", eui,
		 net_config_role() != NET_CONFIG_OWNER
			 ? "The gateway that runs the network changes its keys."
		 : r.waiting ? "The key change that follows waits: a follower is away."
			     : "The network's keys change: it gets none of the new ones.");
	return setup_page_send(req, note);
}

esp_err_t setup_page_on_rekey(httpd_req_t *req)
{
	if (!setup_page_own_form(req)) {
		return setup_page_send(req, SETUP_PAGE_NOT_OWN);
	}
	return setup_page_send(req, rekey_note(net_config_rekey_start("asked for on the page")));
}

#define MSG_LINE_MAX (48U + 2U * APP_MSGS_KEPT + 2U)

struct lines {
	httpd_req_t *req;
	char *line; /* MSG_LINE_MAX */
};

/* One message as a line: its time (UTC; "+<s>s" from the start without
 * the clock), the node, its length, the octets kept. */
static bool message_line(const app_msgs_msg_t *m, void *user)
{
	struct lines *l = user;
	httpd_req_t *req = l->req;
	char *line = l->line;
	const size_t cap = MSG_LINE_MAX;
	size_t n = 0;

	if (m->wall_s != 0) {
		time_t t = (time_t)m->wall_s;
		struct tm tm;

		gmtime_r(&t, &tm);
		n = strftime(line, cap, "%Y-%m-%dT%H:%M:%SZ", &tm);
	} else {
		n = (size_t)snprintf(line, cap, "+%llds", (long long)(m->up_ms / 1000));
	}
	n += (size_t)snprintf(&line[n], cap - n, " ");
	for (int i = 0; i < 8; i++) {
		n += (size_t)snprintf(&line[n], cap - n, "%02x", m->eui64[i]);
	}
	n += (size_t)snprintf(&line[n], cap - n, " %u ", (unsigned)m->len);
	for (uint16_t i = 0; i < m->kept && n + 3U < cap; i++) {
		n += (size_t)snprintf(&line[n], cap - n, "%02x", m->data[i]);
	}
	line[n++] = '\n';
	return httpd_resp_send_chunk(req, line, (ssize_t)n) == ESP_OK;
}

esp_err_t setup_page_on_messages(httpd_req_t *req)
{
	esp_err_t err = httpd_resp_set_type(req, "text/plain; charset=us-ascii");

	err = err == ESP_OK ? httpd_resp_set_hdr(req, "Cache-Control", "no-store") : err;
	err = err == ESP_OK ? httpd_resp_set_hdr(req, "Content-Disposition",
						 "attachment; filename=\"onrp-app-messages.txt\"")
			    : err;
	struct lines l = {.req = req, .line = malloc(MSG_LINE_MAX)};

	if (err == ESP_OK && l.line != NULL) {
		app_msgs_iter(message_line, &l);
	}
	free(l.line);
	return err == ESP_OK ? httpd_resp_send_chunk(req, NULL, 0) : err;
}
