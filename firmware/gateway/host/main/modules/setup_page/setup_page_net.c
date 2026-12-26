// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_net.c
 * @brief  The setup page's network part (doc/gateway/network-owner.org):
 *         the network the gateway runs (Network ID, Key Index, a key
 *         change's phase and since when), its nodes (EUI-64, Long RD ID,
 *         model, how admitted, the Key Index each holds, its last app
 *         message) and the backup's state — with their forms: remove a
 *         node, change the keys, download the backup, restore one (a
 *         gateway without nodes), the app messages as a text file. Without
 *         a cloud this page is the network's admin (J3).
 */
#include "setup_page_priv.h"

#include <string.h>

#include "esp_timer.h"

#include "modules/app_msgs/app_msgs.h"
#include "modules/backup/backup.h"
#include "modules/join_server/join_registry.h"
#include "modules/join_server/join_server.h"
#include "modules/net_config/net_config.h"
#include "modules/net_config/rekey_step.h"

static const char REKEY_FORM[] =
	"<form method=\"post\" action=\"/rekey\"><button type=\"submit\">Change keys</button>"
	"</form><p>Every node gets new network keys, for a gateway with a cloud over the "
	"connection to it; a node removed gets none.</p>";

static const char REKEY_NO_CLOUD[] =
	"<p>Without the connection to its cloud the gateway cannot send its nodes new keys. The "
	"key change goes on by itself once the connection is back; until then a removed node "
	"still has the network&rsquo;s keys. If that cloud does not come back, disconnect the "
	"gateway from it: then the key change goes on at once.</p>";

static const char NODES_HEAD[] =
	"<div class=\"t\"><table><tr><th>EUI-64</th><th>Long RD ID</th><th>Model</th>"
	"<th>Admitted</th><th>Key Index</th><th>Last message</th><th></th></tr>";

static const char NODES_END[] =
	"</table></div><p>Removing a node changes the network&rsquo;s keys. "
	"<a href=\"/messages.txt\">The last 256 app messages</a> as a text file.</p>";

static const char BACKUP_FORM[] =
	"<form method=\"post\" action=\"/backup\"><label>Passphrase"
	"<input type=\"password\" name=\"pass\" required minlength=\"8\" maxlength=\"128\" "
	"autocomplete=\"new-password\"></label>"
	"<button type=\"submit\">Download the backup</button></form>"
	"<p>The file holds the network and its nodes, and opens only with its "
	"passphrase: keep both. A gateway that replaces this one restores it; "
	"every node then joins again by itself.</p>";

static const char RESTORE_FORM[] =
	"<h2>Restore a backup</h2><p>For a gateway that replaces a dead one: the "
	"network and its nodes from the file. The radio starts the network again "
	"with new keys, and every node joins again by itself.</p>"
	"<form method=\"post\" action=\"/restore\" enctype=\"multipart/form-data\">"
	"<label>Backup file<input type=\"file\" name=\"file\" required></label>"
	"<label>Passphrase<input type=\"password\" name=\"pass\" required maxlength=\"128\" "
	"autocomplete=\"off\"></label>"
	"<button type=\"submit\" class=\"warn\">Restore</button></form>";

static const char *const HOW[] = {"?", "at the gateway", "approved", "known", "another gateway"};

/* "12 s ago", "5 min ago", "3 h ago". */
static esp_err_t send_ago(httpd_req_t *req, int64_t up_ms)
{
	int64_t s = (esp_timer_get_time() / 1000 - up_ms) / 1000;

	return s < 120 ? setup_page_printf(req, "%d s ago", (int)s)
	       : s < 7200 ? setup_page_printf(req, "%d min ago", (int)(s / 60))
			  : setup_page_printf(req, "%d h ago", (int)(s / 3600));
}

/* *no_cloud: a key change waits or stands still for the cloud. */
static esp_err_t send_keys(httpd_req_t *req, const net_config_keys_t *k, bool *no_cloud)
{
	net_config_rekey_t r;
	esp_err_t err = setup_page_printf(req, "Key Index %u", (unsigned)k->seal_index);

	net_config_rekey_get(&r);
	if (net_config_role() != NET_CONFIG_OWNER) {
		return err; /* its key changes are the owner's */
	}
	if (r.phase == REKEY_HANDING_OUT) {
		err = err == ESP_OK ? setup_page_printf(req, "; a key change: Key Index %u goes to "
							     "the nodes, for %u s (",
							(unsigned)k->other_index, (unsigned)r.age_s) : err;
	} else if (r.phase == REKEY_GRACE) {
		err = err == ESP_OK ? setup_page_printf(req, "; a key change: the radio seals with "
							     "the new keys, still opens Key Index "
							     "%u, for %u s (",
							(unsigned)k->other_index, (unsigned)r.age_s) : err;
	}
	if (r.phase != REKEY_NONE) {
		err = err == ESP_OK ? setup_page_text(req, r.reason) : err;
		err = err == ESP_OK ? setup_page_fixed(req, ")") : err;
	}
	if (r.stands_for != REKEY_GO) {
		err = err == ESP_OK ? setup_page_printf(req, "; it stands still: %s",
							rekey_waits_str((rekey_wait_t)r.stands_for))
				    : err;
	}
	if (r.waiting) {
		err = err == ESP_OK ? setup_page_fixed(req, "; a key change waits (") : err;
		err = err == ESP_OK ? setup_page_text(req, r.waiting_reason) : err;
		err = err == ESP_OK ? setup_page_printf(req, "): %s",
							rekey_waits_str((rekey_wait_t)r.waits_for))
				    : err;
	}
	*no_cloud = r.stands_for == REKEY_WAIT_CLOUD || (r.waiting && r.waits_for == REKEY_WAIT_CLOUD);
	return err;
}

struct rows {
	httpd_req_t *req;
	esp_err_t err;
};

static bool node_row(const join_registry_entry_t *e, void *user)
{
	struct rows *r = user;
	httpd_req_t *req = r->req;
	app_msgs_msg_t m;
	uint8_t held, seals;
	char eui[17];
	esp_err_t err;

	for (int i = 0; i < 8; i++) {
		static const char hex[] = "0123456789abcdef";

		eui[2 * i] = hex[e->eui64[i] >> 4];
		eui[2 * i + 1] = hex[e->eui64[i] & 0x0F];
	}
	eui[16] = '\0';
	err = setup_page_printf(req, "<tr><td><code>%s</code></td><td>0x%04x</td><td>%u</td><td>",
				eui, (unsigned)e->long_rd_id, (unsigned)e->hw_model);
	err = err == ESP_OK ? setup_page_fixed(req, e->how < 5U ? HOW[e->how] : HOW[0]) : err;
	err = err == ESP_OK ? setup_page_fixed(req, "</td><td>") : err;
	if (join_server_node_keys(e->long_rd_id, &held, &seals) && held != NET_CONFIG_KEY_NONE) {
		err = err == ESP_OK ? setup_page_printf(req, "%u", (unsigned)held) : err;
	} else {
		err = err == ESP_OK ? setup_page_fixed(req, "&ndash;") : err;
	}
	err = err == ESP_OK ? setup_page_fixed(req, "</td><td>") : err;
	if (app_msgs_last(e->eui64, &m)) {
		err = err == ESP_OK ? send_ago(req, m.up_ms) : err;
		err = err == ESP_OK ? setup_page_printf(req, ", %u octets", (unsigned)m.len) : err;
	} else {
		err = err == ESP_OK ? setup_page_fixed(req, "none since the start") : err;
	}
	err = err == ESP_OK ? setup_page_printf(req, "</td><td><form method=\"post\" "
						     "action=\"/remove\"><input type=\"hidden\" "
						     "name=\"eui64\" value=\"%s\">", eui) : err;
	err = err == ESP_OK ? setup_page_fixed(req, "<button type=\"submit\" class=\"warn\">"
						    "Remove</button></form></td></tr>") : err;
	r->err = err;
	return err == ESP_OK;
}

static esp_err_t send_network(httpd_req_t *req)
{
	net_config_net_t n;
	net_config_keys_t k;
	bool own = net_config_role() == NET_CONFIG_OWNER;
	bool have = net_config_net_get(&n), no_cloud = false;
	uint32_t id = n.network_id;
	esp_err_t err;

	memset(&n, 0, sizeof(n)); /* it held the keys */
	err = setup_page_fixed(req, "<h2>Network</h2><dl><dt>Network ID</dt><dd>");
	if (!have) {
		return err == ESP_OK ? setup_page_fixed(req, "none</dd></dl>") : err;
	}
	net_config_keys_get(&k);
	err = err == ESP_OK ? setup_page_printf(req, "<code>0x%08x</code></dd><dt>Runs</dt><dd>%s"
						     "</dd><dt>Keys</dt><dd>", (unsigned)id,
						own ? "its own network"
						    : "the network of another gateway, through the cloud")
			    : err;
	err = err == ESP_OK ? send_keys(req, &k, &no_cloud) : err;
	memset(&k, 0, sizeof(k));
	err = err == ESP_OK ? setup_page_fixed(req, ".</dd></dl>") : err;
	err = no_cloud && err == ESP_OK ? setup_page_fixed(req, REKEY_NO_CLOUD) : err;
	return own && err == ESP_OK ? setup_page_fixed(req, REKEY_FORM) : err;
}

esp_err_t setup_page_net_send(httpd_req_t *req)
{
	struct rows rows = {.req = req, .err = ESP_OK};
	unsigned int nodes = join_registry_count();
	uint32_t unsaved = 0;
	bool saved = backup_unsaved(&unsaved);
	esp_err_t err = send_network(req);

	err = err == ESP_OK ? setup_page_printf(req, "<h2>Nodes</h2><p>%u node(s) admitted.</p>",
						nodes) : err;
	if (nodes > 0U && err == ESP_OK) {
		err = setup_page_fixed(req, NODES_HEAD);
		if (err == ESP_OK) {
			join_registry_iter(node_row, &rows);
			err = rows.err;
		}
		err = err == ESP_OK ? setup_page_fixed(req, NODES_END) : err;
	} else if (err == ESP_OK) {
		err = setup_page_fixed(req, "<p><a href=\"/messages.txt\">The last 256 app "
					    "messages</a> as a text file.</p>");
	}
	err = err == ESP_OK ? setup_page_fixed(req, "<h2>Backup</h2><p>") : err;
	if (err == ESP_OK && !saved) {
		err = setup_page_fixed(req, "No backup downloaded yet.");
	} else if (err == ESP_OK) {
		err = unsaved == 0U ? setup_page_fixed(req, "The last download holds every node.")
				    : setup_page_printf(req, "The last download lacks %u admission(s) "
							     "and removal(s).", (unsigned)unsaved);
	}
	err = err == ESP_OK ? setup_page_fixed(req, "</p>") : err;
	err = err == ESP_OK ? setup_page_fixed(req, BACKUP_FORM) : err;
	if (nodes == 0U && err == ESP_OK) {
		err = setup_page_fixed(req, RESTORE_FORM);
	}
	return err;
}
