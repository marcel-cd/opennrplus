// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The end of a join at the join server (plan 5.5, 2.9; rules K2, C1): the
 * join library's joined() callback, after join_admit.c said ok and the
 * Join Response is made. The OSCORE context of the join becomes the
 * node's record (join_osc.c) with what the Join Response gave it — the
 * sealing pair, no configuration yet; then the admission is reported, so
 * that its report carries the record of this join, and the pair the node
 * holds; the update scan follows after its secured association. On the
 * join task. Keys never logged.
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

void join_update_on_joined(void *user, const struct onrp_jrc_node *node,
			   const struct onrp_oscore *osc)
{
	join_registry_entry_t e;
	net_config_keys_t k;
	struct onrp_member_state st;

	(void)user;
	if (!join_registry_find(node->eui64, &e)) {
		return;
	}
	/* The Join Response's pair (join_admit.c), no configuration yet. */
	net_config_keys_get(&k);
	st = (struct onrp_member_state){k.seal_index, k.seal_index, 0U};
	memset(&k, 0, sizeof(k));
	if (join_osc_put(e.long_rd_id, osc, &st) != ESP_OK) {
		ESP_LOGW(TAG, "the join's context not stored: no updates for this node");
		join_osc_remove(e.long_rd_id); /* nor the one of an earlier join */
	}
	join_update_drop(node->eui64); /* an update under its old context */
	join_need_done(node->eui64);
	/* The admission's report, now that the join's record is stored: with
	 * it (plan 2.9); then the pair it holds. */
	join_report_node(s_admitted == JOIN_REPORT_ADMITTED ? JOIN_REPORT_ADMITTED
							    : JOIN_REPORT_REJOINED, &e);
	s_admitted = 0;
	join_report_node(JOIN_REPORT_KEYS, &e);
	join_update_kick_later(); /* after its secured association */
}
