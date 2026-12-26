// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_backup.c
 * @brief  The setup page's backup forms (doc/gateway/network-owner.org,
 *         Backup): download — a passphrase, then the file, once — and
 *         restore — a file and its passphrase, only on a gateway without
 *         nodes. Both wait for the gateway's button (setup_page_ask()):
 *         with the file of a stranger's passphrase the network would be
 *         his. The passphrase never goes to the log or a URL, and is
 *         wiped after use or when nobody pressed (setup_page_wait.c).
 */
#include "setup_page_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

#include "modules/backup/backup.h"
#include "modules/backup/backup_crypt.h"
#include "modules/join_server/join_registry.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "setup_page";

#define PASS_MIN    8U
#define FORM_MAX    (3U * BACKUP_PASS_MAX + 16U) /* "pass=" and the passphrase, URL-encoded */
#define RESTORE_MAX (32U * 1024U)                /* a file of 128 nodes is ~14 KiB */

/* Makes the file; the page hands it out, once (setup_page_on_file()). */
static void run_backup(setup_page_action_t *a, char *note, size_t cap)
{
	esp_err_t err = backup_make(a->secret, &a->file, &a->file_len);

	if (err != ESP_OK) {
		a->file = NULL;
	}
	strlcpy(note, err == ESP_OK ? "The backup is made: its download starts now."
		      : err == ESP_ERR_INVALID_STATE ? "This gateway has no network."
						     : "No backup could be made just now.", cap);
}

esp_err_t setup_page_on_backup(httpd_req_t *req)
{
	char body[FORM_MAX], pass[FORM_MAX] = "";
	char from[SETUP_PAGE_ADDR_MAX];
	setup_page_action_t *a = NULL;
	const char *wrong = NULL;

	if (!setup_page_body(req, body, sizeof(body)) ||
	    httpd_query_key_value(body, "pass", pass, sizeof(pass)) != ESP_OK) {
		wrong = "That passphrase is too long.";
	} else {
		setup_page_form_decode(pass);
		wrong = strlen(pass) < PASS_MIN ? "A passphrase of at least 8 characters, please."
			: strlen(pass) > BACKUP_PASS_MAX ? "That passphrase is too long."
							 : NULL;
	}
	memset(body, 0, sizeof(body));
	if (wrong == NULL && (a = setup_page_action_new(run_backup, "download a backup")) != NULL) {
		strlcpy(a->secret, pass, sizeof(a->secret));
		setup_page_peer(req, from, sizeof(from));
		snprintf(a->what, sizeof(a->what), "the browser at %s gets a backup of the network: its "
			 "keys and its nodes, in a file the passphrase typed there opens.", from);
	}
	memset(pass, 0, sizeof(pass));
	return wrong != NULL ? setup_page_send(req, wrong) : setup_page_ask(req, a);
}

esp_err_t setup_page_on_file(httpd_req_t *req)
{
	char token[PAGE_TOKEN_HEX], name[64];
	net_config_net_t net;
	size_t len = 0;
	char *file;
	esp_err_t err;

	setup_page_token(req, token);
	file = setup_page_wait_file(token, &len);
	if (file == NULL) {
		return setup_page_send(req, "There is no backup to download here: each one can be "
					    "downloaded once, within a minute.");
	}
	(void)net_config_net_get(&net);
	snprintf(name, sizeof(name), "attachment; filename=\"onrp-backup-%08x.txt\"",
		 (unsigned)net.network_id);
	memset(&net, 0, sizeof(net));
	err = httpd_resp_set_type(req, "text/plain; charset=us-ascii");
	err = err == ESP_OK ? httpd_resp_set_hdr(req, "Content-Disposition", name) : err;
	err = err == ESP_OK ? httpd_resp_send(req, file, (ssize_t)len) : err;
	free(file); /* encrypted: nothing to wipe */
	if (err == ESP_OK) {
		backup_downloaded();
		ESP_LOGI(TAG, "the backup was downloaded");
	}
	return err;
}

static const char HAS_NODES[] =
	"This gateway has nodes: a backup goes only onto a gateway without nodes.";

static const char *restore_note(esp_err_t err, uint32_t id, unsigned int nodes, char *buf,
				size_t cap)
{
	if (err == ESP_OK) {
		snprintf(buf, cap, "Restored: the network 0x%08x with %u node(s). The radio starts it "
				   "again with new keys; every node joins again by itself.",
			 (unsigned)id, nodes);
		return buf;
	}
	return err == ESP_ERR_INVALID_STATE ? HAS_NODES
	       : err == ESP_ERR_INVALID_CRC ? "That passphrase does not open this file, or the "
					      "file was changed."
	       : err == ESP_ERR_INVALID_ARG ? "That is not a backup file of an OpenNR+ gateway."
	       : err == ESP_ERR_NO_MEM      ? "Not enough memory just now: try again."
	       : err == ESP_ERR_NOT_FINISHED ? "The gateway is still trying the firmware it was "
					      "updated to: try again in a minute."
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

static void run_restore(setup_page_action_t *a, char *note, size_t cap)
{
	unsigned int nodes = 0;
	uint32_t id = 0;
	esp_err_t err = backup_restore(a->file, a->file_len, a->secret, &id, &nodes);
	const char *text = restore_note(err, id, nodes, note, cap);

	if (text != note) {
		strlcpy(note, text, cap);
	}
	free(a->file); /* not one to download */
	a->file = NULL;
}

/* The restore form's two fields into a new action; NULL: *wrong says
 * why, or no memory (*wrong stays). */
static setup_page_action_t *restore_from(const char *body, size_t len, const char *boundary,
					 const char **wrong)
{
	setup_page_part_t file, pass;
	setup_page_action_t *a;

	if (!setup_page_part(body, len, boundary, "file", &file) || file.len == 0U ||
	    !setup_page_part(body, len, boundary, "pass", &pass) || pass.len == 0U ||
	    pass.len > BACKUP_PASS_MAX) {
		*wrong = "A backup file and its passphrase, please.";
		return NULL;
	}
	a = setup_page_action_new(run_restore, "restore a backup");
	if (a == NULL || (a->file = malloc(file.len)) == NULL) {
		setup_page_action_free(a);
		return NULL;
	}
	memcpy(a->file, file.data, file.len);
	a->file_len = file.len;
	memcpy(a->secret, pass.data, pass.len); /* the rest is 0 */
	strlcpy(a->what, "this gateway gives up its own network and runs the one in the backup file, "
			 "with that one's nodes.", sizeof(a->what));
	return a;
}

esp_err_t setup_page_on_restore(httpd_req_t *req)
{
	setup_page_action_t *a;
	const char *wrong = NULL;
	char boundary[80], *body;

	if (join_registry_count() > 0U) {
		return setup_page_send(req, HAS_NODES);
	}
	if (!setup_page_boundary(req, boundary, sizeof(boundary))) {
		return setup_page_send(req, "That was not the restore form.");
	}
	body = read_all(req);
	if (body == NULL) {
		return setup_page_send(req, "That file is too large for a backup.");
	}
	a = restore_from(body, req->content_len, boundary, &wrong);
	memset(body, 0, req->content_len);
	free(body);
	return wrong != NULL ? setup_page_send(req, wrong) : setup_page_ask(req, a);
}
