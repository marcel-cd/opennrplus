// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The end of a join at the join server (rules K2, C1). Before the "ok"
 * (join_admit.c) the OSCORE context of the join becomes the node's record
 * (join_osc.c) with what the Join Response gives it — the sealing pair, no
 * configuration yet; a pair that another one took the place of meanwhile
 * does not count: the node gets the new one by an update. After it, in the
 * join library's joined() callback, the admission is reported, so that its
 * report carries that record, and the pair the node holds; the update scan
 * follows after its secured association. On the join task. Keys never
 * logged.
 */

#include <string.h>

#include "esp_log.h"

#include "join_priv.h"
#include "join_report.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "join_update";

static uint8_t s_admitted; /* the join under way: admitted, or again (join_admit.c) */

void join_update_admitted(uint8_t change)
{
	s_admitted = change;
}

bool join_update_store(uint32_t long_rd_id, const struct onrp_oscore *osc, uint8_t key_index,
		       unsigned int pairs)
{
	struct onrp_member_state st = {key_index, key_index, 0U};
	esp_err_t err;

	/* In one go with the look at the count: a pair replaced from here on
	 * clears the record after (join_server_pair_changes()). */
	join_osc_lock();
	if (pairs != net_config_pairs()) {
		(void)onrp_member_forget(&st, key_index);
	}
	err = join_osc_put(long_rd_id, osc, &st);
	join_osc_unlock();
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "the join's record is not stored: %s", esp_err_to_name(err));
	}
	return err == ESP_OK;
}

void join_update_on_joined(void *user, const struct onrp_jrc_node *node,
			   const struct onrp_oscore *osc)
{
	join_registry_entry_t e;

	(void)user;
	(void)osc; /* stored before the ok */
	if (!join_registry_find(node->eui64, &e)) {
		return;
	}
	join_update_drop(node->eui64); /* an update under its old context */
	join_need_done(node->eui64);
	join_report_node(s_admitted == JOIN_REPORT_ADMITTED ? JOIN_REPORT_ADMITTED
							    : JOIN_REPORT_REJOINED, &e);
	s_admitted = 0;
	join_report_node(JOIN_REPORT_KEYS, &e);
	join_update_kick_later(); /* after its secured association */
}
