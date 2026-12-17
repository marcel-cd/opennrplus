// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_backup.c
 * @brief  The setup page's backup forms (doc/gateway/network-owner.org,
 *         Backup): download — a passphrase, the file back as the answer —
 *         and restore — a file and its passphrase, only on a gateway
 *         without nodes. A POST from another site's page changes nothing
 *         (Origin). The passphrase never goes to the log and is wiped
 *         after use.
 */
#include "setup_page_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

#include "modules/backup/backup.h"
#include "modules/backup/backup_crypt.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "setup_page";

#define PASS_MIN    8U
#define FORM_MAX    (3U * BACKUP_PASS_MAX + 16U) /* "pass=" and the passphrase, URL-encoded */
#define RESTORE_MAX (32U * 1024U)                /* a file of 128 nodes is ~14 KiB */

esp_err_t setup_page_on_backup(httpd_req_t *req)
{
	char body[FORM_MAX], pass[FORM_MAX], name[48];
	net_config_net_t net;
	char *file = NULL;
	size_t len = 0;
	esp_err_t err;

	if (!setup_page_own_form(req)) {
		return setup_page_send(req, SETUP_PAGE_NOT_OWN);
	}
	if (!setup_page_body(req, body, sizeof(body)) ||
	    httpd_query_key_value(body, "pass", pass, sizeof(pass)) != ESP_OK) {
		memset(body, 0, sizeof(body));
		return setup_page_send(req, "That passphrase is too long.");
	}
	memset(body, 0, sizeof(body));
	setup_page_form_decode(pass);
	if (strlen(pass) < PASS_MIN) {
		memset(pass, 0, sizeof(pass));
		return setup_page_send(req, "A passphrase of at least 8 characters, please.");
	}
	err = backup_make(pass, &file, &len);
	memset(pass, 0, sizeof(pass));
	if (err != ESP_OK) {
		return setup_page_send(req, err == ESP_ERR_INVALID_STATE ? "This gateway has no network."
					    : err == ESP_ERR_INVALID_ARG ? "That passphrase is too long."
					    : "No backup could be made just now.");
	}
	(void)net_config_net_get(&net);
	snprintf(name, sizeof(name), "attachment; filename=\"onrp-backup-%08x.txt\"",
		 (unsigned)net.network_id);
	memset(&net, 0, sizeof(net));
	err = httpd_resp_set_type(req, "text/plain; charset=us-ascii");
	err = err == ESP_OK ? httpd_resp_set_hdr(req, "Cache-Control", "no-store") : err;
	err = err == ESP_OK ? httpd_resp_set_hdr(req, "Content-Disposition", name) : err;
	err = err == ESP_OK ? httpd_resp_send(req, file, (ssize_t)len) : err;
	free(file);
	if (err == ESP_OK) {
		backup_downloaded();
		ESP_LOGI(TAG, "the backup was downloaded");
	}
	return err;
}

static const char *restore_note(esp_err_t err, uint32_t id, unsigned int nodes, char *buf,
				size_t cap)
{
	if (err == ESP_OK) {
		snprintf(buf, cap, "Restored: the network 0x%08x with %u node(s). The radio starts it "
				   "again with new keys; every node joins again by itself.",
			 (unsigned)id, nodes);
		return buf;
	}
	return err == ESP_ERR_INVALID_STATE ? "This gateway has nodes: a backup goes only onto a "
					      "gateway without nodes."
	       : err == ESP_ERR_INVALID_CRC ? "That passphrase does not open this file, or the "
					      "file was changed."
	       : err == ESP_ERR_INVALID_ARG ? "That is not a backup file of an OpenNR+ gateway."
	       : err == ESP_ERR_NO_MEM      ? "Not enough memory just now: try again."
					    : "The backup could not be restored.";
}

/* The whole body, on the heap (PSRAM); NULL if it is too long or the
 * connection went. */
static char *read_all(httpd_req_t *req)
{
	char *body = req->content_len <= RESTORE_MAX ? malloc(req->content_len + 1U) : NULL;
	size_t got = 0;

	while (body != NULL && got < req->content_len) {
		int n = httpd_req_recv(req, &body[got], req->content_len - got);

		if (n <= 0) {
			free(body);
			return NULL;
		}
		got += (size_t)n;
	}
	if (body != NULL) {
		body[got] = '\0';
	}
	return body;
}

esp_err_t setup_page_on_restore(httpd_req_t *req)
{
	char boundary[80], pass[BACKUP_PASS_MAX + 1U], note[SETUP_PAGE_NOTE_MAX];
	setup_page_part_t file, pp;
	unsigned int nodes = 0;
	uint32_t id = 0;
	esp_err_t err = ESP_ERR_INVALID_ARG;
	char *body;

	if (!setup_page_own_form(req)) {
		return setup_page_send(req, SETUP_PAGE_NOT_OWN);
	}
	if (!setup_page_boundary(req, boundary, sizeof(boundary))) {
		return setup_page_send(req, "That was not the restore form.");
	}
	body = read_all(req);
	if (body == NULL) {
		return setup_page_send(req, "That file is too large for a backup.");
	}
	if (setup_page_part(body, req->content_len, boundary, "file", &file) &&
	    setup_page_part(body, req->content_len, boundary, "pass", &pp) && pp.len > 0U &&
	    pp.len <= BACKUP_PASS_MAX) {
		memcpy(pass, pp.data, pp.len);
		pass[pp.len] = '\0';
		err = backup_restore(file.data, file.len, pass, &id, &nodes);
		memset(pass, 0, sizeof(pass));
	}
	memset(body, 0, req->content_len);
	free(body);
	return setup_page_send(req, restore_note(err, id, nodes, note, sizeof(note)));
}
