// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The network's backup on the gateway — see backup.h. The plaintext and
 * what it is made of hold the join key: on the heap (PSRAM) only while a
 * backup is made or restored, wiped after. Never logged. */

#include "backup.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include <psa/crypto.h>

#include "backup_codec.h"
#include "backup_crypt.h"
#include "config/config.h"
#include "modules/join_server/join_registry.h"
#include "modules/join_server/join_server.h"
#include "modules/join_server/join_store.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_fleet/slip_fleet.h"

static const char *TAG = "backup";

static uint32_t s_made_at; /* the registry's changes of the last file made */

bool backup_unsaved(uint32_t *n)
{
	uint32_t at = UINT32_MAX;

	(void)config_get_u32(CFG_BACKUP_AT, &at);
	*n = join_registry_changes() - at;
	return at != UINT32_MAX;
}

void backup_downloaded(void)
{
	(void)config_set_u32(CFG_BACKUP_AT, s_made_at);
}

static bool add_node(const join_registry_entry_t *e, void *user)
{
	backup_t *b = user;
	backup_node_t *n = &b->node[b->count];

	if (b->count >= BACKUP_NODES_MAX || join_registry_key(e->eui64, n->x, n->y) != ESP_OK) {
		return b->count < BACKUP_NODES_MAX;
	}
	memcpy(n->eui64, e->eui64, sizeof(n->eui64));
	n->long_rd_id = e->long_rd_id;
	n->model = e->hw_model;
	n->how = e->how;
	b->count++;
	return true;
}

/* The network as it is into b; false: none stored. */
static bool gather(backup_t *b)
{
	net_config_net_t net;
	net_config_join_t join;
	bool ok = net_config_net_get(&net);

	memset(b, 0, sizeof(*b));
	if (ok) {
		b->network_id = net.network_id;
		b->sink_long_rd_id = net.sink_long_rd_id;
		/* The join key the nodes pinned: the network's, else the own. */
		ok = (net_config_join_get(&join) && join.has_key) ||
		     join_server_own_key(join.key) == ESP_OK;
		b->long_first = join.long_first;
		b->long_last = join.long_last;
		memcpy(b->join_key, join.key, sizeof(b->join_key));
		join_registry_iter(add_node, b);
	}
	memset(&net, 0, sizeof(net));
	memset(&join, 0, sizeof(join));
	return ok;
}

esp_err_t backup_make(const char *pass, char **file, size_t *len)
{
	uint8_t salt[BACKUP_SALT_LEN], nonce[BACKUP_NONCE_LEN];
	backup_t *b = malloc(sizeof(*b));
	uint8_t *plain = malloc(BACKUP_PLAIN_MAX);
	size_t cap = backup_file_max(BACKUP_PLAIN_MAX), n = 0;
	char *out = malloc(cap);
	esp_err_t err = b == NULL || plain == NULL || out == NULL ? ESP_ERR_NO_MEM : ESP_OK;
	int rc = 0;

	*file = NULL;
	s_made_at = join_registry_changes();
	if (err == ESP_OK && !gather(b)) {
		err = ESP_ERR_INVALID_STATE;
	}
	if (err == ESP_OK) {
		n = backup_encode(b, plain, BACKUP_PLAIN_MAX);
		esp_fill_random(salt, sizeof(salt));
		esp_fill_random(nonce, sizeof(nonce));
		(void)psa_crypto_init(); /* done by the join server already */
		rc = backup_seal(plain, n, pass, BACKUP_ITERATIONS, salt, nonce, out, cap, len);
		err = rc == 0 ? ESP_OK : rc == -EINVAL ? ESP_ERR_INVALID_ARG
				       : rc == -ENOMEM ? ESP_ERR_NO_MEM : ESP_FAIL;
	}
	if (err == ESP_OK) {
		ESP_LOGI(TAG, "a backup of the network 0x%08x with %u node(s) made",
			 (unsigned)b->network_id, (unsigned)b->count);
		*file = out;
		out = NULL;
	}
	if (b != NULL) {
		memset(b, 0, sizeof(*b));
	}
	if (plain != NULL) {
		memset(plain, 0, BACKUP_PLAIN_MAX);
	}
	free(b);
	free(plain);
	free(out);
	return err;
}

/* The nodes of b into the registry, with their Long RD IDs: how many. */
static unsigned int add_all(const backup_t *b)
{
	unsigned int added = 0;

	for (uint16_t i = 0; i < b->count; i++) {
		const backup_node_t *n = &b->node[i];
		join_registry_entry_t e;
		uint8_t how = n->how >= JOIN_HOW_LOCAL && n->how <= JOIN_HOW_CLOUD ? n->how
										    : JOIN_HOW_LOCAL;

		if (n->long_rd_id == 0u || n->long_rd_id > JOIN_REGISTRY_LONG_ID_LAST ||
		    join_registry_add(n->eui64, n->x, n->y, n->model, (join_how_t)how,
				      n->long_rd_id, &e) != ESP_OK) {
			ESP_LOGW(TAG, "node %u of the backup (Long RD ID 0x%04x) not restored",
				 (unsigned)i, (unsigned)n->long_rd_id);
			continue;
		}
		added++;
	}
	return added;
}

static esp_err_t open_file(const char *file, size_t len, const char *pass, backup_t *b)
{
	uint8_t *plain = malloc(BACKUP_PLAIN_MAX);
	size_t n = 0;
	int rc;

	if (plain == NULL) {
		return ESP_ERR_NO_MEM;
	}
	(void)psa_crypto_init();
	rc = backup_open(file, len, pass, plain, BACKUP_PLAIN_MAX, &n);
	rc = rc == 0 ? backup_decode(plain, n, b) : rc;
	memset(plain, 0, BACKUP_PLAIN_MAX);
	free(plain);
	return rc == 0 ? ESP_OK
	       : rc == -EBADMSG ? ESP_ERR_INVALID_CRC
	       : rc == -EINVAL || rc == -ENOSPC ? ESP_ERR_INVALID_ARG
	       : rc == -ENOMEM ? ESP_ERR_NO_MEM : ESP_FAIL;
}

esp_err_t backup_restore(const char *file, size_t len, const char *pass, uint32_t *network_id,
			 unsigned int *nodes)
{
	net_config_adopt_t a = {.has_keys = false}; /* new MAC keys, Key Index 0 */
	backup_t *b;
	esp_err_t err;

	*network_id = 0;
	*nodes = 0;
	if (join_registry_count() > 0u) {
		return ESP_ERR_INVALID_STATE;
	}
	b = malloc(sizeof(*b));
	err = b != NULL ? open_file(file, len, pass, b) : ESP_ERR_NO_MEM;
	if (err == ESP_OK) {
		a.network_id = b->network_id;
		a.sink_long_rd_id = b->sink_long_rd_id;
		a.long_first = b->long_first;
		a.long_last = b->long_last;
		memcpy(a.join_key, b->join_key, sizeof(a.join_key));
		/* A store that takes no nodes: known before the keys change. */
		err = join_store_mend();
	}
	if (err == ESP_OK) {
		err = net_config_adopt(&a, "restored from a backup");
	}
	if (err == ESP_OK) {
		*network_id = b->network_id;
		*nodes = add_all(b);
		(void)slip_fleet_dump_roster(); /* the radio names them by their Long RD IDs */
		s_made_at = join_registry_changes();
		backup_downloaded(); /* the registry is the backup's */
		ESP_LOGI(TAG, "the network 0x%08x restored with %u of %u node(s)",
			 (unsigned)*network_id, *nodes, (unsigned)b->count);
	}
	memset(&a, 0, sizeof(a));
	if (b != NULL) {
		memset(b, 0, sizeof(*b));
		free(b);
	}
	return err;
}
